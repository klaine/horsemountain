#include "hm_game.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const float LOD_PRESET_SCALES[7] = { 0.45f, 1.00f, 1.75f, 2.80f, 4.20f, 6.00f, 8.50f };
static const char *LOD_PRESET_NAMES[7]  = { "Low", "Normal", "High", "Ultra", "Extreme", "Insane", "Sub-Metre+" };

/* General 4x4 matrix inverse (Gauss-Jordan / cofactor) for exact sky rays & isometric mouse floor picking */
static hm_mat4 hm_mat4_invert(hm_mat4 m) {
    const float *a = m.m;
    float inv[16];
    inv[0]  =  a[5]*a[10]*a[15] - a[5]*a[11]*a[14] - a[9]*a[6]*a[15] + a[9]*a[7]*a[14] + a[13]*a[6]*a[11] - a[13]*a[7]*a[10];
    inv[4]  = -a[4]*a[10]*a[15] + a[4]*a[11]*a[14] + a[8]*a[6]*a[15] - a[8]*a[7]*a[14] - a[12]*a[6]*a[11] + a[12]*a[7]*a[10];
    inv[8]  =  a[4]*a[9]*a[15]  - a[4]*a[11]*a[13] - a[8]*a[5]*a[15] + a[8]*a[7]*a[13] + a[12]*a[5]*a[11] - a[12]*a[7]*a[9];
    inv[12] = -a[4]*a[9]*a[14]  + a[4]*a[10]*a[13] + a[8]*a[5]*a[14] - a[8]*a[6]*a[13] - a[12]*a[5]*a[10] + a[12]*a[6]*a[9];
    inv[1]  = -a[1]*a[10]*a[15] + a[1]*a[11]*a[14] + a[9]*a[2]*a[15] - a[9]*a[3]*a[14] - a[13]*a[2]*a[11] + a[13]*a[3]*a[10];
    inv[5]  =  a[0]*a[10]*a[15] - a[0]*a[11]*a[14] - a[8]*a[2]*a[15] + a[8]*a[3]*a[14] + a[12]*a[2]*a[11] - a[12]*a[3]*a[10];
    inv[9]  = -a[0]*a[9]*a[15]  + a[0]*a[11]*a[13] + a[8]*a[1]*a[15] - a[8]*a[3]*a[13] - a[12]*a[1]*a[11] + a[12]*a[3]*a[9];
    inv[13] =  a[0]*a[9]*a[14]  - a[0]*a[10]*a[13] - a[8]*a[1]*a[14] + a[8]*a[2]*a[13] + a[12]*a[1]*a[10] - a[12]*a[2]*a[9];
    inv[2]  =  a[1]*a[6]*a[15]  - a[1]*a[7]*a[14]  - a[5]*a[2]*a[15] + a[5]*a[3]*a[14] + a[13]*a[2]*a[7]  - a[13]*a[3]*a[6];
    inv[6]  = -a[0]*a[6]*a[15]  + a[0]*a[7]*a[14]  + a[4]*a[2]*a[15] - a[4]*a[3]*a[14] - a[12]*a[2]*a[7]  + a[12]*a[3]*a[6];
    inv[10] =  a[0]*a[5]*a[15]  - a[0]*a[7]*a[13]  - a[4]*a[1]*a[15] + a[4]*a[3]*a[13] + a[12]*a[1]*a[7]  - a[12]*a[3]*a[5];
    inv[14] = -a[0]*a[5]*a[14]  + a[0]*a[6]*a[13]  + a[4]*a[1]*a[14] - a[4]*a[2]*a[13] - a[12]*a[1]*a[6]  + a[12]*a[2]*a[5];
    inv[3]  = -a[1]*a[6]*a[11]  + a[1]*a[7]*a[10]  + a[5]*a[2]*a[11] - a[5]*a[3]*a[10] - a[9]*a[2]*a[7]   + a[9]*a[3]*a[6];
    inv[7]  =  a[0]*a[6]*a[11]  - a[0]*a[7]*a[10]  - a[4]*a[2]*a[11] + a[4]*a[3]*a[10] + a[8]*a[2]*a[7]   - a[8]*a[3]*a[6];
    inv[11] = -a[0]*a[5]*a[11]  + a[0]*a[7]*a[9]   + a[4]*a[1]*a[11] - a[4]*a[3]*a[9]  - a[8]*a[1]*a[7]   + a[8]*a[3]*a[5];
    inv[15] =  a[0]*a[5]*a[10]  - a[0]*a[6]*a[9]   - a[4]*a[1]*a[10] + a[4]*a[2]*a[9]  + a[8]*a[1]*a[6]   - a[8]*a[2]*a[5];
    float det = a[0]*inv[0] + a[1]*inv[4] + a[2]*inv[8] + a[3]*inv[12];
    hm_mat4 out = { { 0 } };
    if (fabsf(det) < 1e-12f) { out.m[0]=out.m[5]=out.m[10]=out.m[15]=1.0f; return out; }
    float id = 1.0f / det;
    for (int i = 0; i < 16; i++) out.m[i] = inv[i] * id;
    return out;
}

static bool raycast_plane_y(const hm_mat4 *inv_vp, hm_vec3 cam_pos, float ndc_x, float ndc_y, float plane_y, float *out_x, float *out_z) {
    const float *m = inv_vp->m;
    float fx = m[0]*ndc_x + m[4]*ndc_y + m[8]*1.0f  + m[12];
    float fy = m[1]*ndc_x + m[5]*ndc_y + m[9]*1.0f  + m[13];
    float fz = m[2]*ndc_x + m[6]*ndc_y + m[10]*1.0f + m[14];
    float fw = m[3]*ndc_x + m[7]*ndc_y + m[11]*1.0f + m[15];
    if (fabsf(fw) < 1e-5f) return false;
    hm_vec3 d = hm_v3_norm(hm_v3(fx / fw - cam_pos.x, fy / fw - cam_pos.y, fz / fw - cam_pos.z));
    if (d.y > -1e-3f) return false;
    float t = (plane_y - cam_pos.y) / d.y;
    if (t < 0.0f || t > 250.0f) return false;
    *out_x = cam_pos.x + d.x * t;
    *out_z = cam_pos.z + d.z * t;
    return true;
}

static void apply_taa_jitter(hm_game *g, hm_mat4 *proj, float viewport_w, float viewport_h) {
    if (g->aa_mode != HM_AA_TAA || viewport_w < 16.0f || viewport_h < 16.0f) {
        g->jitter_x = 0.0f; g->jitter_y = 0.0f;
        return;
    }
    static const float hx[8] = { 0.500f, 0.250f, 0.750f, 0.125f, 0.625f, 0.375f, 0.875f, 0.0625f };
    static const float hy[8] = { 0.333f, 0.667f, 0.111f, 0.444f, 0.778f, 0.222f, 0.556f, 0.889f };
    uint32_t idx = g->frame_index & 7u;
    g->jitter_x = (hx[idx] - 0.5f) * (2.0f / viewport_w);
    g->jitter_y = (hy[idx] - 0.5f) * (2.0f / viewport_h);
    proj->m[8] += g->jitter_x;
    proj->m[9] += g->jitter_y;
}

const char *hm_game_aa_name(hm_aa_mode m) {
    switch (m) {
        case HM_AA_MSAA4: return "4x MSAA";
        case HM_AA_MSAA2: return "2x MSAA";
        case HM_AA_FXAA:  return "FXAA";
        case HM_AA_TAA:   return "TAA";
        case HM_AA_OFF:   return "Off";
        default:          return "4x MSAA";
    }
}

const char *hm_game_tonemap_name(hm_tonemap_mode m) {
    switch (m) {
        case HM_TONE_ACES:    return "ACES Filmic";
        case HM_TONE_AGX:     return "AgX";
        case HM_TONE_NEUTRAL: return "Neutral";
        default:              return "Photo";
    }
}

const char *hm_game_cam_name(hm_cam_mode m) {
    switch (m) {
        case HM_CAM_BEHIND: return "Behind";
        case HM_CAM_BESIDE: return "Beside";
        case HM_CAM_ISO:    return "Iso";
        case HM_CAM_CINEMA: return "Cinema";
        case HM_CAM_FREE:   return "Free";
        default:            return "Behind";
    }
}

void hm_game_set_aa_mode(hm_game *g, hm_aa_mode mode) {
    if (mode >= HM_AA_COUNT) mode = HM_AA_MSAA4;
    g->aa_mode = mode;
}

void hm_game_set_tonemap_mode(hm_game *g, hm_tonemap_mode mode) {
    if (mode >= HM_TONE_COUNT) mode = HM_TONE_PHOTO;
    g->tonemap_mode = mode;
}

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

/* The day's sun, and the evening's, lower and further round (`SUN` and `EVENING_SUN` in `game/slopeLand.ts`). */
static const hm_vec3 DAY_SUN = { -0.6f, 0.42f, -0.5f }, EVENING_SUN = { -0.39f, 0.26f, -0.676f };

const char *hm_game_weather_name(hm_weather_kind w) {
    switch (w) {
        case HM_WX_CLEAR:    return "Clear Sun";
        case HM_WX_SNOW:     return "Snowfall";
        case HM_WX_WHITEOUT: return "Whiteout";
        case HM_WX_NIGHT:    return "Aurora Night";
        case HM_WX_EVENING:  return "Evening Sun";
        default:             return "Alpine";
    }
}

const char *hm_game_wildness_name(float w) {
    if (w < 0.35f) return "Mild";
    if (w < 0.65f) return "Sport";
    if (w < 0.90f) return "Wild";
    return "Insane";
}

void hm_game_cycle_wildness(hm_game *g) {
    static const float levels[4] = { 0.25f, 0.55f, 0.78f, 1.00f };
    int cur = 0;
    for (int i = 0; i < 4; i++) {
        if (fabsf(g->trick_wildness - levels[i]) < 0.12f) { cur = i; break; }
    }
    g->trick_wildness = levels[(cur + 1) % 4];
}

bool hm_game_init(hm_game *g, const char *slope_path, const char *village_path,
                  char *err_buf, int err_cap) {
    memset(g, 0, sizeof(*g));
    if (!hm_slice_load(slope_path, &g->slice, err_buf, err_cap)) {
        return false;
    }

    hm_world_build(&g->world, &g->slice, village_path);

    /* Place cave mouths at steep natural rock cliffsides and carve camp pads + open tunnel throats before ridge-shade & CDLOD! */
    hm_dungeon_init(&g->dungeon, &g->slice);
    for (int ci = 0; ci < g->dungeon.mouth_count; ci++) {
        hm_slice_carve_cave(&g->slice, g->dungeon.mouth_pos[ci], g->dungeon.mouth_yaw[ci], g->dungeon.camp_pos[ci]);
    }

    hm_vec3 clear[2 * sizeof(g->dungeon.mouth_pos) / sizeof(g->dungeon.mouth_pos[0])];
    int clears = 0;
    for (int ci = 0; ci < g->dungeon.mouth_count; ci++) { clear[clears++] = g->dungeon.mouth_pos[ci]; clear[clears++] = g->dungeon.camp_pos[ci]; }
    hm_world_refine_land(&g->world, &g->slice, clear, clears);

    /* The resort's own sun (`SUN` in `game/slopeLand.ts`, which the browser takes for `sunFrom` on loading it): lower and further round
     * than the default the w2 runs keep, (-0.55, 0.75, -0.35), so that the snow's relief shows and the ridges' shadows reach as far. */
    g->sun_dir = hm_v3_norm(DAY_SUN);
    hm_slice_build_ridge_shade(&g->slice, g->sun_dir);

    if (!hm_cdlod_build(&g->cdlod, &g->slice)) {
        if (err_buf) snprintf(err_buf, (size_t)err_cap, "Failed building CDLOD quadtree");
        hm_world_free(&g->world);
        hm_slice_free(&g->slice);
        return false;
    }

    hm_score_init(&g->score);
    hm_combat_init(&g->combat);
    hm_village_init(&g->village, &g->world, &g->slice);
    hm_anim_init(&g->anim);
    hm_spectacle_init(&g->spectacle);
    hm_peers_init(&g->peers);

    g->fovy_deg = 50.0f;
    g->aa_mode = HM_AA_MSAA4;
    g->tonemap_mode = HM_TONE_PHOTO; /* the browser's `photoTone`, at its exposure of 1.04 */
    g->lod_preset = 2;
    g->lod_scale = LOD_PRESET_SCALES[2];
    g->micro_detail = true;
    g->ultra_materials = true;
    g->shadows_on = true;
    g->weather_on = false;
    g->minimap_on = true;
    g->hud_on = true;
    g->steer_guide_on = false;     /* Matches browser `guideOn = false`: off by default, toggleable in Settings */
    g->mouse_steer = true;         /* Exact browser desktop mouse/touchpad steering default (`byMouse(true)`)! */
    g->cam_dist_mult = 1.0f;
    g->blur_level = 0.5f;          /* Exact browser default (`blurLevel = 0.5` in `slope.ts` L11257) */
    g->focus_dist = 10.0f;
    g->proj_near = 0.5f;
    g->proj_far  = 11400.0f;
    g->prev_vp_valid = false;
    g->camp_left_run = -1;
    g->bloom_on = true;
    g->slow_mo_jumps = true;
    g->tricks_by_hand = false;
    g->trick_wildness = 0.78f; /* Wild default: full 360/540/Cork 720/Backflip/Barrel Roll variety! */
    g->off_piste_on = true;
    g->tree_help = 3;
    g->time_scale = 1.0f;
    g->phys_accum = 0.0f;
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
    g->skier.checking_kicker = -1;
    g->skier.told_kicker = -1;
    g->camp_stopping = false;
    g->camp_left_run = -1;
    g->phys_accum = 0.0f;
    g->time_scale = 1.0f;
    g->skier.x = p0.x;
    g->skier.z = p0.y;
    g->skier.y = hm_slice_height(&g->slice, p0.x, p0.y);
    g->skier.start_y = g->skier.y;
    g->skier.heading = heading;
    g->skier.facing  = heading;
    g->skier.ski_yaw = heading;
    g->skier.ski_rel = 0.0f;
    g->skier.brake_side = 1.0f;
    g->skier.shove_timer = 1.6f; /* exact browser `pushOff()` (`SHOVE.long = 1.6`) */
    g->skier.flick_l = 0.3f;
    g->skier.flick_r = 0.3f;
    g->skier.ground_n = hm_slice_normal(&g->slice, p0.x, p0.y);
    g->skier.speed = 6.5f;
    g->skier.vx = sinf(heading) * g->skier.speed;
    g->skier.vz = cosf(heading) * g->skier.speed;
    {
        float gx0 = (hm_slice_height(&g->slice, p0.x + 1.0f, p0.y) - hm_slice_height(&g->slice, p0.x - 1.0f, p0.y)) * 0.5f;
        float gz0 = (hm_slice_height(&g->slice, p0.x, p0.y + 1.0f) - hm_slice_height(&g->slice, p0.x, p0.y - 1.0f)) * 0.5f;
        float r0 = gx0 * sinf(heading) + gz0 * cosf(heading);
        g->skier.vy = (g->skier.speed * r0) / sqrtf(1.0f + r0 * r0);
    }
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
    hm_vec3 left0 = hm_v3(fwd0.z, 0.0f, -fwd0.x);
    g->cam_ahead    = fwd0;
    g->cam_travel   = fwd0;
    g->cam_iso_turn = hm_v3_norm(hm_v3_add(hm_v3_scale(fwd0, 0.70710678f), hm_v3_scale(left0, 0.70710678f)));
    g->cam_follow   = hm_v3(g->skier.x, g->skier.y, g->skier.z);
    g->cam_eye_off  = hm_v3(-fwd0.x * 9.0f, 3.4f, -fwd0.z * 9.0f);
    g->cam_look_off = hm_v3( fwd0.x * 6.0f, 0.6f,  fwd0.z * 6.0f);
    g->cam_pos      = hm_v3_add(g->cam_follow, g->cam_eye_off);
    g->cam_target   = hm_v3_add(g->cam_follow, g->cam_look_off);
    g->cam_placed   = false;
    g->cam_was_foot = false;
    g->slow_active  = false;
    g->slow_after   = 0.0f;
    g->cinema_air_shot_set = false;
    g->cinema_shot_t1 = -1.0f;
    g->cam_yaw = heading;
    g->cam_pitch = -0.18f;
    g->fovy_deg = 50.0f;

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
    g->skier.heading = heading; g->skier.facing = heading; g->skier.ski_yaw = heading; g->skier.ski_rel = 0.0f;
    g->skier.ground_n = hm_slice_normal(&g->slice, vx, vz);
    g->skier.speed = 0.0f; g->skier.vx = 0.0f; g->skier.vz = 0.0f;
    g->skier.airborne = false; g->skier.fallen = false; g->skier.on_foot = true; g->skier.vy = 0.0f;
    hm_world_reset_tracks(&g->world);

    hm_vec3 fwd0 = hm_v3(sinf(heading), 0.0f, cosf(heading));
    g->cam_ahead = fwd0;
    g->cam_travel = fwd0;
    g->cam_follow = hm_v3(g->skier.x, g->skier.y + 1.0f, g->skier.z);
    g->cam_placed = false;
    g->cam_was_foot = true;
    g->cam_swing_t = 10.0f;
    g->cam_pos = hm_v3(g->skier.x - fwd0.x * 14.9f, g->skier.y + 11.1f, g->skier.z - fwd0.z * 14.9f);
    g->cam_target = g->cam_follow;
    g->cam_yaw = heading;
    g->fovy_deg = 38.0f;
    hm_score_banner(&g->score, "THREEWATERS VILLAGE", "Walk inside the Inn, Ylva's Stall, or Lake Lodge! ([E] interact · [T] skis/walk)", 4.2f);
}

static void snap_dungeon_camera(hm_game *g) {
    const float pitch = 56.0f * (float)M_PI / 180.0f;
    float d_iso = 18.0f * hm_clampf(g->cam_dist_mult, 0.65f, 1.75f);
    float iy = g->dungeon.iso_yaw;
    g->cam_follow = hm_v3(g->dungeon.px, g->dungeon.py + 1.0f, g->dungeon.pz);
    g->cam_target = g->cam_follow;
    g->cam_pos = hm_v3(
        g->cam_target.x - sinf(iy) * d_iso * cosf(pitch),
        g->cam_target.y + d_iso * sinf(pitch),
        g->cam_target.z - cosf(iy) * d_iso * cosf(pitch)
    );
    g->cam_yaw = iy;
    g->fovy_deg = 38.0f;
}

static void skier_take_off(hm_game *g, hm_vec3 v, float nose, float pop, bool plain, bool want_roll);
/* Thrown into the air by something other than the snow (out of the ice tunnel, off the giant ice jump): a flight of its own, going the way it is
   thrown. It had flown on with the last jump's spin, clock and sideways speed. */
static void flung(hm_game *g, float vx, float vy, float vz) {
    hm_skier *sk = &g->skier;
    sk->ask_x = sk->ask_y = 0.0f; sk->plan.active = false; sk->out_bump = 0.0f;
    skier_take_off(g, hm_v3(vx, vy, vz), 0.0f, 0.0f, false, false);
    sk->from_kicker = true;
}

void hm_game_enter_cave(hm_game *g) {
    if (g->dungeon.mode != HM_CAVE_NONE) {
        hm_dungeon_exit_to_slope(&g->dungeon, &g->slice,
                                 &g->skier.x, &g->skier.y, &g->skier.z,
                                 &g->skier.heading, &g->skier.speed, &g->skier.vy, &g->skier.airborne);
        g->skier.on_foot = false; g->skier.fallen = false; g->skier.facing = g->skier.heading; g->skier.ski_yaw = g->skier.heading; g->skier.ski_rel = 0.0f;
        g->skier.tuck_amt = g->skier.tall_amt = 0.0f;
        flung(g, sinf(g->skier.heading) * g->skier.speed, g->skier.vy, cosf(g->skier.heading) * g->skier.speed);
        hm_vec3 fwd0 = hm_v3(sinf(g->skier.heading), 0.0f, cosf(g->skier.heading));
        g->cam_ahead = fwd0; g->cam_travel = fwd0;
        g->cam_follow = hm_v3(g->skier.x, g->skier.y, g->skier.z);
        g->cam_eye_off = hm_v3(-fwd0.x * 9.0f, 3.4f, -fwd0.z * 9.0f);
        g->cam_look_off = hm_v3(fwd0.x * 6.0f, 0.6f, fwd0.z * 6.0f);
        g->cam_pos = hm_v3_add(g->cam_follow, g->cam_eye_off);
        g->cam_target = hm_v3_add(g->cam_follow, g->cam_look_off);
        g->cam_placed = false; g->cam_was_foot = false;
        g->fovy_deg = 50.0f;
        return;
    }
    hm_dungeon_enter(&g->dungeon, g->active_run, &g->score, g->daily_dungeon, false, false);
    snap_dungeon_camera(g);
}

void hm_game_enter_deeps(hm_game *g) {
    hm_dungeon_enter(&g->dungeon, g->active_run, &g->score, g->daily_dungeon, false, true);
    snap_dungeon_camera(g);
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
    sk->g180_active = false;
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

/* How high the eye takes the skier to be (`eyeHeight` in `slope.ts`): drawn after its own height as a weight on a spring is, so that a
   steady slope is followed with nothing lost and a bump a hand high passes under the skier and not under the eye. */
static float eye_height(hm_game *g, float y, float dt) {
    if (!g->cam_placed || !isfinite(g->cam_y) || fabsf(y - g->cam_y) > 6.0f) {
        g->cam_y = g->cam_was_y = y; g->cam_vy = g->cam_lift = 0.0f;
    } else if (dt > 0.0f) {
        const float k = 9.0f, was = g->cam_was_y, v = (y - was) / dt;
        int n = (int)ceilf(dt * 120.0f);
        if (n < 1) n = 1;
        const float h = dt / (float)n;
        for (int i = 1; i <= n; i++) {
            float to = was + (y - was) * ((float)i / (float)n);
            g->cam_vy += (k * k * (to - g->cam_y) + 2.0f * k * (v - g->cam_vy)) * h;
            g->cam_y += g->cam_vy * h;
        }
        g->cam_was_y = y;
    }
    return g->cam_y;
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
    /* (After the finish, a run begun again: it had stood at the top with its brakes on.) */
    if (g->score.run_finished) hm_score_begin_run(&g->score, &g->world, g->active_run);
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

static inline float wrap_angle(float a) {
    const float TWO_PI = 6.2831853f;
    a = fmodf(a + (float)M_PI, TWO_PI);
    if (a < 0.0f) a += TWO_PI;
    return a - (float)M_PI;
}

static hm_vec3 normal_at_step(const hm_game *g, float x, float z, float e) {
    float hx = (ground_with_kickers(g, x + e, z) - ground_with_kickers(g, x - e, z)) / (2.0f * e);
    float hz = (ground_with_kickers(g, x, z + e) - ground_with_kickers(g, x, z - e)) / (2.0f * e);
    return hm_v3_norm(hm_v3(-hx, 1.0f, -hz));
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

/* Exact `TRICK_POOL` from `game/slope.ts` L5879-5903! */
typedef struct {
    hm_air_kind kind;
    int         halves;
    int         flips;
    bool        cork;
    int         style; /* 0=none, 1=mute, 2=tail, 3=spread, 4=layout, 5=daffy, 6=truck driver; (flips below nothing: made forwards) */
    float       wild;
    float       need;
} hm_trick_entry;

static const hm_trick_entry HM_TRICK_POOL[] = {
    { HM_AIR_AIR,    0, 0, false, 1, 0.02f, 0.85f }, /* Mute grab */
    { HM_AIR_AIR,    0, 0, false, 3, 0.06f, 0.85f }, /* Spread eagle */
    { HM_AIR_AIR,    0, 0, false, 5, 0.08f, 0.90f }, /* Daffy */
    { HM_AIR_FLIGHT, 0, 0, false, 0, 0.10f, 0.70f }, /* Ski-jump flight */
    { HM_AIR_AIR,    0, 0, false, 6, 0.12f, 0.95f }, /* Truck driver */
    { HM_AIR_AIR,    0, 0, false, 2, 0.14f, 0.85f }, /* Tail grab */
    { HM_AIR_AIR,    1, 0, false, 0, 0.20f, 0.75f }, /* 180 */
    { HM_AIR_AIR,    2, 0, false, 0, 0.30f, 0.95f }, /* 360 */
    { HM_AIR_AIR,    1, 0, false, 1, 0.34f, 0.95f }, /* 180 mute */
    { HM_AIR_FLIP,   0, 1, false, 0, 0.42f, 1.00f }, /* Backflip */
    { HM_AIR_AIR,    2, 0, false, 2, 0.46f, 1.10f }, /* 360 tail grab */
    { HM_AIR_FLIP,   0,-1, false, 0, 0.48f, 1.05f }, /* Front flip */
    { HM_AIR_ROLL,   0, 1, false, 0, 0.50f, 1.25f }, /* Barrel roll */
    { HM_AIR_AIR,    3, 0, false, 0, 0.52f, 1.05f }, /* 540 */
    { HM_AIR_FLIP,   0, 1, false, 4, 0.56f, 1.10f }, /* Layout backflip */
    { HM_AIR_ROLL,   0, 1, false, 1, 0.60f, 1.40f }, /* Barrel roll mute */
    { HM_AIR_AIR,    4, 0, false, 0, 0.62f, 1.20f }, /* 720 */
    { HM_AIR_AIR,    3, 0, true,  0, 0.67f, 1.15f }, /* Cork 540 */
    { HM_AIR_FLIP,   2, 1, false, 0, 0.72f, 1.22f }, /* Backflip 360 */
    { HM_AIR_FLIP,   3,-1, false, 0, 0.78f, 1.35f }, /* Misty 540 */
    { HM_AIR_AIR,    4, 0, true,  0, 0.80f, 1.30f }, /* Cork 720 */
    { HM_AIR_AIR,    5, 0, false, 0, 0.86f, 1.48f }, /* 900 */
    { HM_AIR_FLIP,   0, 2, false, 0, 0.88f, 1.50f }, /* Double backflip */
    { HM_AIR_FLIP,   4, 1, false, 0, 0.90f, 1.48f }, /* Backflip 720 */
    { HM_AIR_AIR,    4, 2, true,  0, 0.94f, 1.70f }, /* Double cork 720 */
    { HM_AIR_AIR,    6, 0, false, 0, 0.96f, 1.65f }, /* 1080 */
    { HM_AIR_AIR,    7, 0, false, 0, 0.98f, 1.85f }, /* 1260 */
    { HM_AIR_AIR,    6, 2, true,  0, 1.00f, 1.78f }, /* Double cork 1080 */
    { HM_AIR_AIR,    7, 0, true,  0, 1.02f, 1.92f }, /* Cork 1260 */
    { HM_AIR_AIR,    7, 2, true,  0, 1.04f, 1.98f }, /* Double cork 1260 */
    { HM_AIR_AIR,    8, 0, false, 0, 1.06f, 2.02f }, /* 1440 */
    { HM_AIR_AIR,    8, 0, true,  0, 1.08f, 2.08f }, /* Cork 1440 */
    { HM_AIR_AIR,    8, 2, true,  0, 1.10f, 2.12f }, /* Double cork 1440 */
    { HM_AIR_AIR,    9, 0, false, 0, 1.12f, 2.30f }, /* 1620 */
    { HM_AIR_AIR,   10, 0, false, 0, 1.16f, 2.55f }, /* 1800 */
};

/* Exact `kickerFlight` landing blow + airtime for `safeOff(k)` (`game/slope.ts` L6058-6064) */
static float kicker_flight_blow(const hm_game *g, const hm_kicker *k, float lip_speed, float *out_air_t) {
    float lip_x = k->x + k->dir_x * (k->length * 0.5f);
    float lip_z = k->z + k->dir_z * (k->length * 0.5f);
    float h_m = hm_game_surface_height(g, lip_x - k->dir_x, lip_z - k->dir_z);
    float h_p = hm_game_surface_height(g, lip_x + k->dir_x, lip_z + k->dir_z);
    float a = atanf((h_p - h_m) * 0.5f) + atanf((2.0f * k->height) / fmaxf(k->length, 1.0f));
    float vx = k->dir_x * lip_speed * cosf(a);
    float vz = k->dir_z * lip_speed * cosf(a);
    float vy = lip_speed * sinf(a);
    float qx = lip_x, qz = lip_z;
    float qy = hm_game_surface_height(g, lip_x, lip_z) + k->height + 0.02f;
    const float dt = 1.0f / 60.0f;
    float air_t = 0.0f;
    for (int step = 0; step < 360; step++) {
        float vm = sqrtf(vx * vx + vy * vy + vz * vz);
        vy -= 9.81f * dt;
        float drag = 1.0f - 0.004f * vm * dt;
        vx *= drag; vy *= drag; vz *= drag;
        qx += vx * dt; qy += vy * dt; qz += vz * dt;
        air_t += dt;
        float gh = hm_game_surface_height(g, qx, qz);
        if (qy <= gh) {
            hm_vec3 gn = hm_slice_normal(&g->slice, qx, qz);
            float blow = fmaxf(0.0f, -(vx * gn.x + vy * gn.y + vz * gn.z));
            if (out_air_t) *out_air_t = air_t;
            return blow;
        }
    }
    if (out_air_t) *out_air_t = air_t;
    return 0.0f;
}

static float kicker_safe_off(const hm_game *g, hm_kicker *k) {
    if (k->cached_safe_off > 0.0f) return k->cached_safe_off;
    /* Fastest lip speed whose landing blow stays <= SPEED_CHECK.blow (13.0 m/s) */
    float best = 36.0f;
    for (float v = 14.0f; v <= 36.0f; v += 1.0f) {
        if (kicker_flight_blow(g, k, v, NULL) > 13.0f) { best = fmaxf(13.5f, v - 1.0f); break; }
    }
    k->cached_safe_off = best;
    return best;
}

/* Exact `soak(v)` (`slope.ts` L6040-6050): absorbs excessive lip speed so steep kickers don't unfairly crash! */
static void soak_velocity(hm_game *g, hm_vec3 *v) {
    if (g->demo_mode) return;
    const hm_skier *sk = &g->skier;
    for (int i = 0; i < g->world.kicker_count; i++) {
        hm_kicker *k = &g->world.kickers[i];
        float rx = sk->x - k->x, rz = sk->z - k->z;
        float along = rx * k->dir_x + rz * k->dir_z;
        float to_lip = k->length * 0.5f - along;
        float off = rx * k->dir_z - rz * k->dir_x;
        if (fabsf(to_lip) > 2.5f || fabsf(off) > k->width * 0.5f + 1.0f) continue;
        float safe = 0.97f * kicker_safe_off(g, k);
        float spd = hm_v3_len(*v);
        if (spd > safe && spd > 1e-3f) {
            float sc = safe / spd;
            v->x *= sc; v->y *= sc; v->z *= sc;
        }
        return;
    }
}

/* Exact `tooFast()` Speed Check (`slope.ts` L6068-6082) */
static bool too_fast_for_kicker(hm_game *g) {
    hm_skier *sk = &g->skier;
    if (sk->airborne || sk->fallen || g->score.run_finished || g->demo_mode) {
        sk->checking_kicker = -1;
        return false;
    }
    float gx = sinf(sk->heading), gz = cosf(sk->heading);
    for (int i = 0; i < g->world.kicker_count; i++) {
        hm_kicker *k = &g->world.kickers[i];
        float rx = sk->x - k->x, rz = sk->z - k->z;
        float along = rx * k->dir_x + rz * k->dir_z;
        float to_foot = -along - k->length * 0.5f;
        float off = rx * k->dir_z - rz * k->dir_x;
        float hdg_err = atan2f(gx * k->dir_z - gz * k->dir_x, gx * k->dir_x + gz * k->dir_z);
        if (to_foot <= 4.0f || to_foot > 120.0f || fabsf(off) > k->width * 0.5f + 1.0f || fabsf(hdg_err) > 0.35f) continue;
        float safe = kicker_safe_off(g, k);
        float over = sk->speed - safe;
        if (over <= 0.0f) continue;
        if (sk->checking_kicker != i && over < 3.0f) continue;
        float need_dist = (sk->speed * sk->speed - safe * safe) / (2.0f * 4.5f) + 10.0f;
        if (sk->checking_kicker != i && to_foot > need_dist) continue;
        sk->checking_kicker = i;
        return true;
    }
    sk->checking_kicker = -1;
    return false;
}

/* Exact `kickerAhead()` (`slope.ts` L6014-6022) */
static int kicker_ahead(const hm_game *g, float *out_to_lip) {
    const hm_skier *sk = &g->skier;
    float gx = sinf(sk->heading), gz = cosf(sk->heading);
    float max_reach = fmaxf(12.0f, sk->speed * 1.6f);
    for (int i = 0; i < g->world.kicker_count; i++) {
        const hm_kicker *k = &g->world.kickers[i];
        float rx = sk->x - k->x, rz = sk->z - k->z;
        float along = rx * k->dir_x + rz * k->dir_z;
        float to_lip = k->length * 0.5f - along;
        float off = rx * k->dir_z - rz * k->dir_x;
        float hdg_err = atan2f(gx * k->dir_z - gz * k->dir_x, gx * k->dir_x + gz * k->dir_z);
        if (to_lip > 0.0f && to_lip < max_reach && fabsf(off) < k->width * 0.5f + 0.4f && fabsf(hdg_err) < 0.6f) {
            if (out_to_lip) *out_to_lip = to_lip;
            return i;
        }
    }
    return -1;
}

/* Exact `pickTrick()` (`slope.ts` L5976-6000) weighted by wildness & available airtime! */
static void pick_planned_trick(hm_game *g, int k_idx, float t_lip) {
    hm_skier *sk = &g->skier;
    hm_kicker *k = &g->world.kickers[k_idx];
    float est_air = 0.0f;
    float safe = kicker_safe_off(g, k);
    float launch_v = fminf(fmaxf(sk->speed, 10.0f), 0.97f * safe);
    kicker_flight_blow(g, k, launch_v, &est_air);
    /* Ramp climb & drag discount (exact 0.95 factor from `slope.ts` L5980) */
    float air_easy = est_air * 0.92f;
    float air_tuck = (sk->ask_y > 0.3f) ? (est_air * 0.97f) : air_easy;

    /* Wildness: slider/setting when pure ski, or earned from Flow/Orcs when Orc Hunt is ON (`wildness()`) */
    float w = g->combat.enabled ? hm_clampf((g->score.flow - 1.0f) / 2.2f + g->trick_wildness * 0.35f, 0.15f, 1.0f)
                                : g->trick_wildness;

    const int n_pool = (int)(sizeof(HM_TRICK_POOL) / sizeof(HM_TRICK_POOL[0]));
    float weights[sizeof(HM_TRICK_POOL) / sizeof(HM_TRICK_POOL[0])];
    float total_w = 0.0f;
    for (int i = 0; i < n_pool; i++) {
        const hm_trick_entry *e = &HM_TRICK_POOL[i];
        float avail = (e->kind == HM_AIR_FLIGHT || e->cork) ? air_tuck : air_easy;
        float need = e->need + (e->halves >= 4 ? 0.06f : 0.0f);
        bool time_ok = (need <= avail);
        bool setup_ok = (!(e->kind == HM_AIR_FLIGHT || e->cork) || t_lip > 1.25f)
                     && (e->kind != HM_AIR_FLIP || t_lip > 0.8f);
        if (time_ok && setup_ok) {
            float dw = (e->wild - w) / 0.16f;
            weights[i] = expf(-dw * dw) + 0.002f;
            total_w += weights[i];
        } else {
            weights[i] = 0.0f;
        }
    }

    uint32_t h = (uint32_t)(k_idx * 2654435761u) ^ (uint32_t)(++sk->trick_picks * 2246822519u)
               ^ (uint32_t)(g->time_sec * 100.0f);
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    float r01 = (float)(h & 0xFFFFu) / 65536.0f;
    float side = ((h >> 16) & 1u) ? 1.0f : -1.0f;

    memset(&sk->plan, 0, sizeof(sk->plan));
    sk->plan.active = true;
    sk->plan.in_air = false;
    sk->plan.kicker_idx = k_idx;
    sk->plan.side = side;

    if (total_w <= 1e-6f) {
        sk->plan.kind = HM_AIR_AIR;
        sk->plan.halves = 0;
        return;
    }
    float pick = r01 * total_w;
    int chosen = 0;
    for (int i = 0; i < n_pool; i++) {
        if (weights[i] <= 0.0f) continue;
        pick -= weights[i];
        chosen = i;
        if (pick <= 0.0f) break;
    }
    const hm_trick_entry *ce = &HM_TRICK_POOL[chosen];
    sk->plan.kind   = ce->kind;
    sk->plan.halves = ce->halves;
    sk->plan.flips  = ce->flips < 0 ? -ce->flips : ce->flips;
    sk->plan.front  = ce->flips < 0;
    sk->plan.cork   = ce->cork;
    sk->plan.style  = ce->style;
}

/* Exact `askAtLip(trick, tLip)` (`slope.ts` L5544-5553) */
static void ask_at_lip(const hm_planned_trick *tr, float t_lip, bool *set_x, float *out_x, bool *set_y, float *out_y) {
    *set_x = false; *set_y = false;
    bool tucked = (tr->kind == HM_AIR_FLIGHT || tr->cork);
    if (tucked && t_lip < 1.2f) { *set_y = true; *out_y = 1.0f; }
    else if (tr->kind == HM_AIR_FLIP && t_lip < 0.75f) { *set_y = true; *out_y = -1.0f; }
    else if (t_lip < 0.7f) { *set_y = true; *out_y = 0.0f; }
    if (tr->halves == 0 && t_lip < 0.4f) { *set_x = true; *out_x = 0.0f; }
    if (tr->halves > 0 && t_lip < 0.27f) { *set_x = true; *out_x = tr->side * (tr->halves > 1 ? 0.9f : 0.45f); }
}

/* Exact `askInAir(trick, a)` (`slope.ts` L5560-5568) */
static void ask_in_air(const hm_planned_trick *tr, const hm_skier *sk, const hm_score_sys *sc, float *out_x, float *out_y) {
    const float TURN = 6.2831853f, SPIN_RATE = 1.9f, FLIP_RATE = 1.3f;
    float left = sk->air_T - sk->air_time;
    int halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
    bool spinning = sk->air_holding && halves < tr->halves;
    float t_spin = fabsf(sk->air_spin_to - sc->spin_rad) / (SPIN_RATE * TURN);
    float t_flip = fabsf(sk->air_flip_to - sc->flip_rad) / fmaxf(FLIP_RATE * TURN * sk->air_rate_flip, 0.2f);
    float t_roll = (sk->air_roll_to != 0.0f) ? fmaxf(0.0f, sk->air_roll_at + sk->air_roll_for - sk->air_time) : 0.0f;
    float to_go = fmaxf(fmaxf(t_spin, t_flip), t_roll);
    bool behind = (to_go > left - 0.42f);
    bool styling = (tr->style != 0 && sk->air_time > 0.14f && left > 0.5f && !spinning);
    float x = spinning ? tr->side * 0.9f : 0.0f;
    float y = (behind && !spinning) ? 1.0f : 0.0f;
    if (styling && (tr->style == HM_GRAB_MUTE || tr->style == HM_GRAB_TAIL)) {
        x = (tr->style == HM_GRAB_MUTE) ? -0.8f : 0.8f;
        y = 0.75f;
    }
    if (styling && (tr->style == HM_GRAB_SPREAD || tr->style == HM_GRAB_LAYOUT) && to_go < left - 0.3f) {
        y = -1.0f;
    }
    if (styling && (tr->style == HM_GRAB_DAFFY || tr->style == HM_GRAB_TRUCK)) {
        x = (tr->style == HM_GRAB_DAFFY) ? -0.8f : 0.8f;
        y = -0.8f;
    }
    *out_x = x;
    *out_y = y;
}

/* Exact `styleOf` & `nameOf` from `game/slope.ts` L2569-2609 */
static int dominant_air_style(const hm_skier *sk) {
    int best = 0;
    float most = 0.25f;
    for (int i = 0; i < 6; i++) {
        if (sk->air_held[i] > most) { most = sk->air_held[i]; best = i + 1; }
    }
    return best;
}

static void format_trick_name(const hm_game *g, const hm_skier *sk, char *out, size_t cap) {
    const float TURN = 6.2831853f;
    int halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
    int flips  = (int)floorf(fabsf(sk->air_flip_to) / TURN + 0.5f);
    int rolls  = (int)floorf(fabsf(sk->air_roll_to) / TURN + 0.5f);
    int style  = dominant_air_style(sk);
    bool cork  = (sk->air_cork > 0.01f);
    bool horse = (g->rider_kind != HM_RIDER_SKIER);
    bool rider = (g->rider_kind == HM_RIDER_MOUNTED);
    const char *grab_h = rider ? "superman whip" : "whip";
    const char *grab_H = rider ? "Superman whip" : "Whip";
    char base[64];

    if (sk->air_kind == HM_AIR_HOP) {
        snprintf(out, cap, "Hop");
        return;
    } else if (sk->air_kind == HM_AIR_FLIGHT) {
        snprintf(base, sizeof(base), "Ski-jump flight");
    } else if (sk->air_kind == HM_AIR_ROLL) {
        const char *rn = rolls > 1 ? "Double barrel roll" : "Barrel roll";
        if (style == HM_GRAB_MUTE || style == HM_GRAB_TAIL) {
            snprintf(base, sizeof(base), "%s %s", rn, horse ? grab_h : (style == HM_GRAB_MUTE ? "mute" : "tail grab"));
        } else {
            snprintf(base, sizeof(base), "%s", rn);
        }
    } else if (sk->air_kind == HM_AIR_FLIP) {
        char fcore[48];
        const char *back = flips > 2 ? "Triple backflip" : (flips > 1 ? "Double backflip" : "Backflip");
        if (sk->air_front) back = flips > 1 ? "Double front flip" : "Front flip";
        if (halves > 0) {
            if (flips == 1 && (halves & 1)) snprintf(fcore, sizeof(fcore), "%s %d", sk->air_front ? "Misty" : "Rodeo", halves * 180);
            else snprintf(fcore, sizeof(fcore), "%s %d", back, halves * 180);
        } else {
            snprintf(fcore, sizeof(fcore), "%s", back);
        }
        char fcore_lo[48];
        snprintf(fcore_lo, sizeof(fcore_lo), "%s", fcore);
        if (fcore_lo[0] >= 'A' && fcore_lo[0] <= 'Z') fcore_lo[0] = (char)(fcore_lo[0] - 'A' + 'a');
        if (style == HM_GRAB_LAYOUT) snprintf(base, sizeof(base), "Layout %s", fcore_lo);
        else if (style == HM_GRAB_MUTE || style == HM_GRAB_TAIL) {
            snprintf(base, sizeof(base), "%s %s", horse ? grab_H : (style == HM_GRAB_MUTE ? "Mute" : "Tail grab"), fcore_lo);
        } else {
            snprintf(base, sizeof(base), "%s", fcore);
        }
    } else {
        char spin_part[48] = "";
        if (halves > 0) {
            if (cork) {
                const char *cp = flips > 2 ? "Triple cork" : (flips > 1 ? "Double cork" : "Cork");
                snprintf(spin_part, sizeof(spin_part), "%s %d", cp, halves * 180);
            } else {
                snprintf(spin_part, sizeof(spin_part), "%d", halves * 180);
            }
        }
        if (style == HM_GRAB_MUTE || style == HM_GRAB_TAIL) {
            if (spin_part[0]) snprintf(base, sizeof(base), "%s %s", spin_part, horse ? grab_h : (style == HM_GRAB_MUTE ? "mute" : "tail grab"));
            else snprintf(base, sizeof(base), "%s", horse ? grab_H : (style == HM_GRAB_MUTE ? "Mute grab" : "Tail grab"));
        } else if (style == HM_GRAB_SPREAD && !spin_part[0]) {
            snprintf(base, sizeof(base), "%s", horse ? (rider ? "Capriole no-hander" : "Capriole") : "Spread eagle");
        } else if (style == HM_GRAB_DAFFY && !spin_part[0]) {
            snprintf(base, sizeof(base), "%s", horse ? (rider ? "Flying gallop salute" : "Flying gallop") : "Daffy");
        } else if (style == HM_GRAB_TRUCK && !spin_part[0]) {
            snprintf(base, sizeof(base), "%s", horse ? (rider ? "Levade salute" : "Levade") : "Truck driver");
        } else if (spin_part[0]) {
            snprintf(base, sizeof(base), "%s", spin_part);
        } else {
            snprintf(base, sizeof(base), "%s", horse ? "Show jump" : "Straight air");
        }
    }

    if (sk->air_from_switch && sk->air_kind != HM_AIR_HOP) {
        if (base[0] >= 'A' && base[0] <= 'Z') base[0] = (char)(base[0] - 'A' + 'a');
        snprintf(out, cap, "Switch %s", base);
    } else {
        snprintf(out, cap, "%s", base);
    }
}

/* Exact `trickPoints(a, far)` from `game/slope.ts` */
static int compute_trick_points(const hm_skier *sk, float far_m) {
    const float TURN = 6.2831853f;
    int halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
    int flips  = (int)floorf(fabsf(sk->air_flip_to) / TURN + 0.5f);
    int rolls  = (int)floorf(fabsf(sk->air_roll_to) / TURN + 0.5f);
    int style  = dominant_air_style(sk);
    float grabbed = 0.0f;
    for (int k = 0; k < 6; k++) grabbed += fminf(1.0f, sk->air_held[k]);
    float base = 50.0f + 100.0f * (float)halves + 400.0f * (float)flips + 200.0f * (float)(flips > 1 ? flips - 1 : 0)
               + 350.0f * (float)rolls + 200.0f * (float)(rolls > 1 ? rolls - 1 : 0)
               + (sk->air_cork > 0.01f ? 150.0f : 0.0f) + 120.0f * fminf(1.5f, grabbed)
               + (sk->air_from_switch ? 100.0f : 0.0f) + (sk->air_front ? 60.0f : 0.0f);
    float pts = base * (1.0f + 0.5f * sk->air_time) + 3.0f * far_m;
    bool did_trick = (sk->air_spin_to != 0.0f || sk->air_flip_to != 0.0f || sk->air_roll_to != 0.0f || style != 0);
    if (sk->air_hand && did_trick) pts *= 1.5f; /* `HAND.pays = 1.5` */
    int rounded = ((int)roundf(pts / 10.0f)) * 10;
    return rounded < 50 ? 50 : rounded;
}

/* Exact `takeOff(v, nose, pop, plain)` from `game/slope.ts` L3168-3204! */
static void skier_take_off(hm_game *g, hm_vec3 v, float nose, float pop, bool plain, bool want_roll) {
    hm_skier *sk = &g->skier;
    const float TURN = 6.2831853f;
    const float FLIP_RATE = 1.3f, TRICK_END = 0.42f, SLOWEST = 0.2f, HOLD = 0.6f;

    /* (In the midst of a ground 180: taken off as far round as it has come, as `takeOff` does.) */
    if (sk->g180_active) {
        sk->facing = wrap_angle(sk->facing + sk->g180_dir * (float)M_PI * sk->g180_rot);
        if (sk->g180_rot > 0.5f) sk->riding_switch = !sk->riding_switch;
        sk->g180_active = false;
        sk->g180_rot = sk->g180_pitch = sk->g180_sink = 0.0f;
    }
    if (!plain) soak_velocity(g, &v);
    if (!plain && sk->out_bump > 0.01f) {
        v.y += (g->combat.jump_mult - 1.0f) * 3.0f; /* gear pop bonus only when boots equipped! */
        /* By hand, sprung off the lip: stood up out of a tuck over the ramp's last moments (`SPRING` in `slope.ts`) */
        if (g->tricks_by_hand && !g->demo_mode && !sk->plan.active) v.y += 1.1f * hm_clampf(3.0f * (sk->coil - sk->tuck_amt), 0.0f, 1.0f);
    }
    float T = time_to_snow(g, hm_v3(sk->x, sk->y, sk->z), v);
    bool is_long = (T > 0.5f);
    bool spinning = !plain && is_long && fabsf(sk->ask_x) > 0.3f;
    float dir = spinning ? (sk->ask_x > 0.0f ? -1.0f : 1.0f) : 0.0f;
    bool tucked = (sk->tuck_amt > 0.55f);

    hm_air_kind stance = !is_long ? HM_AIR_HOP
                       : (tucked && !spinning) ? HM_AIR_FLIGHT
                       : (sk->tall_amt > 0.5f && !plain) ? HM_AIR_FLIP : HM_AIR_AIR;
    const hm_planned_trick *plan = (!plain && sk->plan.active) ? &sk->plan : NULL;
    bool cork = tucked && spinning && (stance == HM_AIR_AIR);
    bool rolls = (stance == HM_AIR_AIR && !spinning && !plain && ((plan && plan->kind == HM_AIR_ROLL) || want_roll));
    hm_air_kind kind = rolls ? HM_AIR_ROLL : stance;
    int flips = (kind == HM_AIR_FLIP) ? ((plan && plan->kind == HM_AIR_FLIP) ? (plan->flips > 0 ? (plan->flips > 3 ? 3 : plan->flips) : 1) : 1)
              : (cork && plan && plan->cork && plan->flips > 1) ? (plan->flips > 3 ? 3 : plan->flips) : 0;

    float avail = fmaxf(0.3f, T - TRICK_END - 0.1f);
    float flip_pace = hm_clampf((float)flips / (FLIP_RATE * avail), SLOWEST, 1.0f);

    sk->airborne = true;
    sk->from_kicker = (!plain && sk->out_bump > 0.01f);
    sk->air_time = 0.0f;
    sk->vx = v.x; sk->vy = v.y; sk->vz = v.z;
    sk->air_kind = kind;
    sk->air_T = T;
    sk->air_left = T;
    sk->air_spin_to = dir * (float)M_PI;
    sk->air_front = (kind == HM_AIR_FLIP && plan && plan->front);
    sk->air_front_at = 0.0f;
    sk->air_flown = 0.0f;
    sk->air_flip_to = (sk->air_front ? 1.0f : -1.0f) * (float)flips * TURN;
    int roll_turns = (plan && plan->flips > 1) ? 2 : 1;
    sk->air_roll_to = rolls ? (plan ? plan->side : 1.0f) * TURN * (float)roll_turns : 0.0f;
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
    sk->air_pop0 = pop;
    sk->air_set  = sk->tall_amt;
    sk->air_roll_tuck = 0.0f;
    sk->air_plain = plain;
    sk->air_hand = (!plain && !plan && g->tricks_by_hand && !g->demo_mode);
    sk->air_from_switch = sk->riding_switch;
    sk->air_from_x = sk->x;
    sk->air_from_z = sk->z;
    for (int i = 0; i < 6; i++) { sk->air_style[i] = 0.0f; sk->air_held[i] = 0.0f; }

    /* Planned tricks set their exact target spin halves off the lip so they pace smoothly over the full flight! */
    if (spinning && plan && plan->halves > 0 && kind != HM_AIR_ROLL) {
        sk->air_spin_to = dir * (float)plan->halves * (float)M_PI;
        sk->air_holding = false;
    }

    g->score.spin_rad = 0.0f;
    g->score.flip_rad = 0.0f;
    g->score.roll_rad = 0.0f;
    g->score.grab_held = false;
    g->score.grab_kind = 0;
    format_trick_name(g, sk, sk->air_trick_name, sizeof(sk->air_trick_name));
}

/* `TREE` in `slope.ts`: thrown only going straight into one (`STRAIGHT`) faster than `HARD`; else on round it, slowed once by `SLOWS` at the most. */
static const float TREE_HARD = 19.0f, TREE_STRAIGHT = 0.85f, TREE_SLOWS = 0.55f;
static bool resolve_obstacle(hm_game *g, hm_hit_info h, hm_vec3 go) {
    if (!h.hit) return false;
    hm_skier *sk = &g->skier;
    sk->x += h.nx * h.into;
    sk->z += h.nz * h.into;
    float into = -(go.x * h.nx + go.z * h.nz);
    if (into <= 0.0f) return false;

    if (sk->grace_timer <= 0.0f && !g->demo_mode && sk->speed * into > TREE_HARD) {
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

static bool resolve_tree(hm_game *g, hm_hit_info h, hm_vec3 go, float dt) {
    g->brushed_for = fmaxf(0.0f, g->brushed_for - dt);
    if (!h.hit) return false;
    hm_skier *sk = &g->skier;
    float into = -(go.x * h.nx + go.z * h.nz);
    if (sk->grace_timer <= 0.0f && !g->demo_mode && into > TREE_STRAIGHT && sk->speed * into > TREE_HARD) {
        trigger_crash(g, h.what);
        return true;
    }
    /* (Between two trees closer than it is broad: held off the one it is against, it squeezes by the other, `intoTree`.) */
    if (into > 0.0f && g->brushed_for > 0.45f && (g->brushed_x != h.tx || g->brushed_z != h.tz)) return false;
    sk->x += h.nx * h.into;
    sk->z += h.nz * h.into;
    if (into <= 0.0f) return false;
    if (g->brushed_for <= 0.0f || g->brushed_x != h.tx || g->brushed_z != h.tz) sk->speed *= 1.0f - TREE_SLOWS * into * into;
    g->brushed_x = h.tx; g->brushed_z = h.tz; g->brushed_for = 0.6f;
    float sx = go.x + h.nx * into, sz = go.z + h.nz * into, share = sqrtf(sx * sx + sz * sz);
    if (share < 0.05f) {
        /* Straight into the middle of it: to the side it is steered to (to the left is `cos h, -sin h`). */
        float left = -h.nz * cosf(sk->heading) - h.nx * sinf(sk->heading), way = (left * (sk->ask_x > 0.0f ? -1.0f : 1.0f) >= 0.0f) ? 1.0f : -1.0f;
        sx = -h.nz * way; sz = h.nx * way; share = 1.0f;
    }
    sx /= share; sz /= share;
    sk->x += sx * sk->speed * into * dt;
    sk->z += sz * sk->speed * into * dt;
    sk->heading = wrap_angle(sk->heading + hm_clampf(wrap_angle(atan2f(sx, sz) - sk->heading), -2.2f * dt, 2.2f * dt));
    return false;
}

/* Steered between the trees by itself (`weaveNow` in `slope.ts`), on top of what is asked: -1 left .. +1 right. Early and by little, harder only
   as a tree comes close, never far from the way the rider meant (`weave_meant`), and gently back to that once by. */
static float weave_now(hm_game *g, float asks, bool may, float body_r, float dt) {
    static const float GIVES[6] = { 0.0f, 0.45f, 0.65f, 0.85f, 1.05f, 1.3f };
    hm_skier *sk = &g->skier;
    int help = g->tree_help < 0 ? 0 : (g->tree_help > 5 ? 5 : g->tree_help);
    static const float OFF[6] = { 0.0f, 12.0f, 17.0f, 22.0f, 28.0f, 36.0f };
    float to = 0.0f, near_by = 0.0f;
    g->weave_meant = wrap_angle(g->weave_meant + wrap_angle(sk->heading - g->weave_meant) * ease_rate(dt, fabsf(asks) > 0.12f ? 7.0f : 0.35f));
    g->weave_wait -= dt;
    if (may && help > 0 && sk->speed > 2.5f) {
        float reach = hm_clampf(sk->speed * (1.0f + 0.28f * (float)help), 9.0f, 56.0f);
        if (g->weave_wait <= 0.0f) { g->weave_wait = 0.1f; g->weave_count = hm_world_trees_about(&g->world, sk->x + sinf(sk->heading) * reach * 0.5f, sk->z + cosf(sk->heading) * reach * 0.5f, reach * 0.5f + 6.0f, g->weave_trees, 256); }
        float back = wrap_angle(g->weave_meant - sk->heading), most = OFF[help] * (float)M_PI / 180.0f, back_risk = 0.0f;
        float room = body_r + 0.25f + 0.11f * (float)help, best = 0.0f, sh = sinf(sk->heading), ch = cosf(sk->heading);
        /* (The last of them, where it goes straight on clear: whether the way back is clear too.) */
        for (int k = 0; k <= 31; k++) {
            float w = k == 31 ? back : (float)((k + 1) / 2) * ((k & 1) ? 1.0f : -1.0f) * (3.0f * (float)M_PI / 180.0f), c = cosf(w), s = sinf(w), worst = 0.0f;
            for (int i = 0; i < g->weave_count; i++) {
                /* (The thin ones it may as well go through.) */
                if (g->weave_trees[i].y < 0.048f * HM_GIVE_UNDER) continue;
                float dx = g->weave_trees[i].x - sk->x, dz = g->weave_trees[i].z - sk->z;
                float f = dx * sh + dz * ch, l = dx * ch - dz * sh, far = f * c + l * s, off = fabsf(l * c - f * s), clear = g->weave_trees[i].y + room;
                if (far > 0.0f && far < reach && off < clear) worst = fmaxf(worst, (1.0f - far / reach) * (0.35f + 0.65f * (1.0f - off / clear)));
            }
            if (k == 0) { best = near_by = worst; if (worst <= 0.02f) k = 30; continue; }
            if (k == 31) { back_risk = worst; break; }
            float out = fabsf(w - back), cost = worst + 0.2f * fabsf(w) + 0.12f * fabsf(w - g->weave_to) + 0.25f * asks * w + 0.22f * out + (near_by < 0.6f ? 2.0f * fmaxf(0.0f, out - most) : 0.0f);
            if (cost < best) { best = cost; to = w; }
        }
        if (g->weave_count && near_by <= 0.02f && fabsf(asks) < 0.12f && fabsf(back) > 0.03f && back_risk <= 0.02f) to = hm_clampf(back, -0.2f, 0.2f) * 0.6f;
    }
    g->weave_to = to;
    float hard = hm_clampf(near_by / 0.6f, 0.0f, 1.0f);
    hard = hard * hard * (3.0f - 2.0f * hard);
    g->weave += (hm_clampf(-to / 0.45f, -1.0f, 1.0f) * GIVES[help] * (0.5f + 0.5f * hard) - g->weave) * ease_rate(dt, 4.0f + 6.0f * hard);
    if (fabsf(g->weave) < 1e-3f) { g->weave = 0.0f; return asks; }
    return hm_clampf(asks * (1.0f - 0.08f * (float)help * fminf(1.0f, fabsf(g->weave))) + g->weave, -1.0f, 1.0f);
}

/* Exact `chestTo(way)` (`slope.ts` L3376): human chest stays turned downhill (0.5), horse follows skis (0.95). */
static float chest_to(float way, float f) {
    float a = fabsf(way), q = (float)M_PI * 0.5f;
    if (a <= q) return f * way;
    return (way >= 0.0f ? 1.0f : -1.0f) * (f * q + (a - q) * (2.0f - f));
}

/* Exact `standCamera(p, up, to)` (`slope.ts` L10469): keeps camera over snow & raises it if terrain blocks sightline to `to`. */
static hm_vec3 stand_camera(const hm_game *g, hm_vec3 p, float up, hm_vec3 to) {
    float gh = ground_with_kickers(g, p.x, p.z) + up;
    if (p.y < gh) p.y = gh;
    for (int tries = 0; tries < 4; tries++) {
        float worst = -1e9f;
        for (int i = 1; i < 12; i++) {
            float u = (float)i / 12.0f;
            float qx = hm_lerpf(p.x, to.x, u);
            float qy = hm_lerpf(p.y, to.y, u);
            float qz = hm_lerpf(p.z, to.z, u);
            float d = ground_with_kickers(g, qx, qz) + 0.4f - qy;
            if (d > worst) worst = d;
        }
        if (worst <= 0.0f) break;
        p.y += worst + 0.5f;
    }
    return p;
}

static inline hm_vec3 over_snow(const hm_game *g, hm_vec3 p, float up) {
    p.y = ground_with_kickers(g, p.x, p.z) + up;
    return p;
}

static uint32_t cam_rng_u32(uint32_t s) {
    s ^= s >> 13; s *= 0x5bd1e995u; s ^= s >> 15;
    return s;
}

static float cam_rng_01(uint32_t s) {
    return (float)(cam_rng_u32(s) & 0xFFFFu) / 65536.0f;
}

/* ---- The cinematic view's director (`Director` in `game/slopeCinema.ts`; asked: "add a better cinematic camera that varies the angles
 * and overall is more cinematic in its framings"): several shots tried, and the one taken from which the skier is seen all through it,
 * not of the size of the one before nor from nearly the same side. Change the two together. ---- */
typedef enum { SHOT_CHASE, SHOT_LOW, SHOT_CRANE, SHOT_DOLLY, SHOT_LEAD, SHOT_ARC, SHOT_TOP, SHOT_PASS, SHOT_TELE, SHOT_WIDE, SHOT_SIDE, SHOT_LANDING, SHOT_ORBIT } hm_shot_kind;
typedef struct { int kind; float t0, t1, side, a, b; hm_vec3 eye; } cine_shot;
typedef struct { hm_vec3 p, way; float speed; } cine_subject;
typedef struct { hm_vec3 eye, look; float fov, roll; } cine_frame;

static bool shot_stands(int kind) { return kind == SHOT_PASS || kind == SHOT_TELE || kind == SHOT_WIDE || kind == SHOT_SIDE || kind == SHOT_LANDING; }
/* How large the skier is in each: 0 small in the land, 1 whole, 2 close; -1, a jump's, any. */
static int shot_size(int kind) {
    static const int SIZE[13] = { 1, 2, 1, 2, 2, 1, 0, 2, 1, 0, -1, -1, -1 };
    return SIZE[kind];
}
/* Where the skier will be `ahead` seconds on, guessed at: on as it goes, over the snow, or through the air it is in and down. */
static cine_subject cine_ahead(const hm_game *g, float ahead) {
    const hm_skier *sk = &g->skier;
    cine_subject s;
    float sp = hypotf(sk->vx, sk->vz);
    bool flying = sk->airborne && sp > 1.0f;
    s.way = flying ? hm_v3(sk->vx / sp, 0.0f, sk->vz / sp) : hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));
    s.speed = flying ? sp : sk->speed;
    s.p = hm_v3(sk->x + s.way.x * s.speed * ahead, sk->y, sk->z + s.way.z * s.speed * ahead);
    float gy = ground_with_kickers(g, s.p.x, s.p.z);
    s.p.y = flying ? fmaxf(gy, sk->y + sk->vy * ahead - 0.5f * 9.81f * ahead * ahead) : (ahead > 0.0f ? gy : sk->y);
    return s;
}
static hm_vec3 cine_by(const hm_game *g, hm_vec3 p, hm_vec3 way, float ahead, float aside, float up) {
    p.x += way.x * ahead + way.z * aside; p.z += way.z * ahead - way.x * aside;
    p.y = ground_with_kickers(g, p.x, p.z) + up;
    return p;
}
static cine_frame cine_view(const hm_game *g, const cine_shot *q, float t, const cine_subject *s, float aspect) {
    cine_frame f;
    float k = hm_clampf((t - q->t0) / fmaxf(0.1f, q->t1 - q->t0), 0.0f, 1.0f), e = smooth01(k), eb = q->b > 0.5f ? e : 1.0f - e;
    float deg = 180.0f, away = 8.0f, high = 2.0f, third = 0.26f, sky = 0.1f, over = 0.5f, shake = 0.0f, on = 0.0f;
    f.fov = 45.0f; f.roll = 0.0f; f.eye = q->eye;
    f.look = hm_v3(s->p.x, s->p.y + 0.95f, s->p.z);
    switch (q->kind) {
        case SHOT_CHASE: deg = hm_lerpf(163, 176, q->a); away = hm_lerpf(6.5f, 9.0f, e); high = hm_lerpf(1.7f, 2.9f, q->b); on = 4.5f; f.fov = 50; third = 0.12f; shake = 0.5f; break;
        case SHOT_LOW:   deg = hm_lerpf(158, 170, q->a); away = hm_lerpf(5.0f, 3.9f, e); high = 0.75f; on = 2.2f; f.look.y += 0.25f; f.fov = 63; third = 0.14f; f.roll = 0.035f * q->side; shake = 1.0f; over = 0.45f; break;
        case SHOT_CRANE: deg = hm_lerpf(168, 176, q->a); away = hm_lerpf(5.5f, 17.0f, eb); high = hm_lerpf(1.2f, 12.5f, eb); on = 5.0f; f.fov = 44; third = 0.1f; break;
        case SHOT_DOLLY: deg = q->b > 0.5f ? hm_lerpf(128, 72, e) : hm_lerpf(74, 122, e); away = hm_lerpf(7.5f, 9.0f, q->a); high = 1.15f; f.fov = 36; third = 0.32f; break;
        case SHOT_LEAD:  deg = hm_lerpf(16, 30, q->a); away = hm_lerpf(14.0f, 8.5f, e); high = 0.95f; f.fov = 29; third = 0.2f; sky = 0.05f; shake = 0.4f; break;
        case SHOT_ARC:   deg = hm_lerpf(60, 150, eb); away = hm_lerpf(15, 19, q->a); high = hm_lerpf(6.5f, 9.5f, e); f.fov = 38; sky = 0.02f; break;
        case SHOT_TOP:   deg = 182; away = 4; high = hm_lerpf(20, 28, e); on = 3.5f; f.fov = 40; third = 0; sky = 0; break;
        case SHOT_ORBIT: deg = q->b > 0.5f ? hm_lerpf(150, 35, e) : hm_lerpf(35, 150, e); away = 7.6f; high = 0.9f; f.fov = 46; third = 0.08f; f.roll = 0.05f * q->side * (1.0f - 2.0f * e); break;
        default: {
            /* Set down, it follows with its lens: so many metres of the picture kept about the skier, between so narrow and so wide. */
            float keep = 3.8f, narrow = 15, wide = 42;
            if (q->kind == SHOT_PASS) { keep = 3.1f; narrow = 20; wide = 56; shake = 0.6f; third = 0.18f; }
            else if (q->kind == SHOT_TELE) { keep = 5.2f; narrow = 7; wide = 34; shake = 0.25f; third = 0.12f; }
            else if (q->kind == SHOT_WIDE) { keep = 17; narrow = 24; sky = 0.42f; third = 0.34f; }
            else if (q->kind == SHOT_LANDING) { narrow = 12; wide = 48; }
            float far_ = fmaxf(1.0f, hm_v3_len(hm_v3_sub(f.eye, s->p)));
            f.fov = hm_clampf(2.0f * atanf(keep / far_) * (180.0f / (float)M_PI), narrow, wide);
        }
    }
    f.look = hm_v3_add(f.look, hm_v3_scale(s->way, on));
    if (!shot_stands(q->kind)) {
        /* Degrees from ahead of the skier: 180 is from behind it. */
        float r = deg * (float)M_PI / 180.0f, c = cosf(r) * away, d = q->side * sinf(r) * away;
        f.eye = hm_v3(s->p.x + s->way.x * c + s->way.z * d, s->p.y + high, s->p.z + s->way.z * c - s->way.x * d);
        f.eye = stand_camera(g, f.eye, over, f.look);
    }
    /* Off the middle, the room on the side it is going to; and a little sky over it. */
    hm_vec3 see = hm_v3_sub(f.look, f.eye);
    float far_ = fmaxf(0.5f, hm_v3_len(see)), half = far_ * tanf(f.fov * (float)M_PI / 360.0f);
    see = hm_v3_scale(see, 1.0f / far_);
    hm_vec3 across = hm_v3_sub(s->way, hm_v3_scale(see, hm_v3_dot(s->way, see)));
    f.look = hm_v3_add(f.look, hm_v3_scale(across, third * half * fminf(aspect, 1.9f)));
    f.look.y += sky * half;
    if (shake > 0.0f) {
        float w = 0.006f * shake * far_ * hm_clampf(s->speed / 16.0f, 0.3f, 1.3f);
        f.look.x += w * (sinf(t * 2.3f) + 0.6f * sinf(t * 5.1f + 1.0f));
        f.look.y += w * (sinf(t * 2.9f + 2.0f) + 0.5f * sinf(t * 6.3f));
        f.look.z += w * sinf(t * 2.6f + 4.0f);
    }
    return f;
}
/* How badly the skier is seen: 1, the land before it; somewhat, a tree in the way. */
static float cine_hidden(const hm_game *g, hm_vec3 eye, hm_vec3 to, const hm_vec3 *trees, int n_trees) {
    for (int i = 0; i < 15; i++) {
        float k = (float)i / 16.0f;
        if (ground_with_kickers(g, hm_lerpf(eye.x, to.x, k), hm_lerpf(eye.z, to.z, k)) > hm_lerpf(eye.y, to.y, k) + (i ? 0.05f : -0.15f)) return 1.0f;
    }
    float worst = 0.0f, dx = to.x - eye.x, dz = to.z - eye.z, ll = dx * dx + dz * dz + 1e-3f;
    for (int i = 0; i < n_trees; i++) {
        float u = ((trees[i].x - eye.x) * dx + (trees[i].z - eye.z) * dz) / ll;
        if (u < -0.05f || u > 0.97f) continue;
        if (hypotf(trees[i].x - eye.x - dx * u, trees[i].z - eye.z - dz * u) < 1.5f) worst = fmaxf(worst, u < 0.35f ? 0.9f : 0.55f);
    }
    return worst;
}
/* The best of several shots of these kinds, from now for `len` seconds; `air`, the flight they are of, or nothing. */
static void cine_choose(hm_game *g, const int *kinds, int n_kinds, float len, float air, int tries, bool first) {
    uint32_t seed = (uint32_t)(++g->cinema_shot_seq * 2654435761u) ^ (uint32_t)(g->time_sec * 100.0f);
    cine_shot last = { g->cinema_shot_kind, g->cinema_shot_t0, g->cinema_shot_t1, g->cinema_shot_side, g->cinema_shot_a, g->cinema_shot_b, g->cinema_shot_eye }, best = last;
    cine_subject now = cine_ahead(g, 0.0f);
    float keep = first || last.side == 0.0f ? (cam_rng_01(seed + 91u) < 0.5f ? 1.0f : -1.0f) : last.side, least = 1e9f;
    hm_vec3 trees[96];
    int n_trees = hm_world_trees_about(&g->world, now.p.x + now.way.x * now.speed * len * 0.5f, now.p.z + now.way.z * now.speed * len * 0.5f, 45.0f + now.speed * len * 0.5f, trees, 96);
    int from = (int)(cam_rng_01(seed + 7u) * (float)n_kinds);
    for (int i = 0; i < tries; i++) {
        uint32_t sd = seed + 131u * (uint32_t)(i + 1);
        cine_shot q = { kinds[(from + i) % n_kinds], g->time_sec, g->time_sec + len, (i & 1) ? -keep : keep, cam_rng_01(sd), cam_rng_01(sd + 17u), { 0 } };
        if (q.kind == SHOT_PASS) { cine_subject s = cine_ahead(g, len * 0.62f); q.eye = cine_by(g, s.p, s.way, 0, q.side * hm_lerpf(2.8f, 4.4f, q.a), hm_lerpf(0.45f, 0.9f, q.b)); }
        else if (q.kind == SHOT_TELE) { cine_subject s = cine_ahead(g, len); q.eye = cine_by(g, s.p, s.way, hm_lerpf(26, 48, q.a), q.side * hm_lerpf(3, 9, q.b), 1.6f); }
        else if (q.kind == SHOT_WIDE) { cine_subject s = cine_ahead(g, len * 0.5f); q.eye = cine_by(g, s.p, s.way, hm_lerpf(10, 34, q.a), q.side * hm_lerpf(38, 62, q.b), 9.0f); q.eye.y = fmaxf(q.eye.y, s.p.y + 7.0f); }
        else if (q.kind == SHOT_SIDE) { cine_subject s = cine_ahead(g, air * 0.5f); q.eye = stand_camera(g, cine_by(g, s.p, s.way, 0, q.side * hm_lerpf(10, 14, q.a), 1.3f), 1.3f, s.p); }
        else if (q.kind == SHOT_LANDING) { cine_subject s = cine_ahead(g, air), m = cine_ahead(g, air * 0.5f); q.eye = stand_camera(g, cine_by(g, s.p, s.way, hm_lerpf(11, 17, q.a), q.side * hm_lerpf(4, 6.5f, q.b), 1.2f), 1.2f, m.p); }
        float hid = 0.0f, far_ = 0.0f, cost;
        for (int j = 0; j <= 4; j++) {
            float ahead = len * (float)j / 4.0f;
            cine_subject s = cine_ahead(g, ahead);
            cine_frame f = cine_view(g, &q, g->time_sec + ahead, &s, 1.7f);
            hm_vec3 see = hm_v3(s.p.x, s.p.y + 0.9f, s.p.z);
            float d = hm_v3_len(hm_v3_sub(f.eye, see));
            hid += cine_hidden(g, f.eye, see, trees, n_trees) / 5.0f + (shot_stands(q.kind) && d < 1.6f ? 0.4f : 0.0f);
            far_ = fmaxf(far_, d);
        }
        cost = 3.0f * hid + (far_ > 140.0f ? 2.0f : 0.0f) + (q.kind == SHOT_TOP ? 0.9f : 0.0f) + 0.25f * cam_rng_01(sd + 53u);
        for (int j = 0; j < 4; j++) if (g->cinema_lately[j] == q.kind + 1) { cost += 0.5f; break; }
        if (!first) {
            if (last.kind == q.kind) cost += 1.2f;
            if (shot_size(q.kind) >= 0 && shot_size(q.kind) == shot_size(last.kind)) cost += 0.35f;
            if (last.side != q.side && q.kind != SHOT_TOP && last.kind != SHOT_TOP) cost += 0.22f;
            /* Less than some thirty degrees round from the last, a cut looks like a slip. */
            hm_vec3 was = hm_v3_norm(hm_v3_sub(cine_view(g, &last, g->time_sec, &now, 1.7f).eye, now.p)), is = hm_v3_norm(hm_v3_sub(cine_view(g, &q, g->time_sec, &now, 1.7f).eye, now.p));
            cost += 0.9f * smooth01((hm_v3_dot(was, is) - 0.75f) / 0.2f);
        }
        if (cost < least) { least = cost; best = q; }
    }
    if (least > 2.7f && air <= 0.0f) best.kind = SHOT_CHASE; /* seen from nowhere among them: from behind, close */
    for (int j = 0; j < 3; j++) g->cinema_lately[j] = g->cinema_lately[j + 1];
    g->cinema_lately[3] = best.kind + 1;
    g->cinema_shot_kind = best.kind; g->cinema_shot_t0 = best.t0; g->cinema_shot_t1 = best.t1; g->cinema_shot_side = best.side;
    g->cinema_shot_a = best.a; g->cinema_shot_b = best.b; g->cinema_shot_eye = best.eye;
    g->cinema_lost = 0.0f;
    g->cam_placed = false;
}

void hm_game_step(hm_game *g, const hm_input *in, float dt, float viewport_w, float viewport_h) {
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 1e-4f) dt = 1.0f / 60.0f;

    g->frame_ms = dt * 1000.0f;
    g->fps_smooth = hm_lerpf(g->fps_smooth, 1.0f / dt, 0.08f);

    /* Exact browser `stepSlowmo` (`slope.ts` L10562-10598):
     *   - Slows to 0.35x during kicker flights with T > 0.6s
     *   - Switches automatically to side-of-kicker Cinema shot during the jump
     *   - Holds the shot for 0.45s AFTER landing, then eases time back & restores the previous view! */
    {
        bool may = g->slow_mo_jumps && !g->paused && g->dungeon.mode == HM_CAVE_NONE
                && !g->skier.on_foot && g->ret.mode == HM_RET_NONE && g->cam_mode != HM_CAM_FREE;
        if (may && g->skier.airborne && g->skier.from_kicker && g->skier.air_T > 0.6f && !g->slow_active) {
            g->slow_active = true;
            g->slow_prev_cam = g->cam_mode;
            g->slow_after = 0.45f;
            if (g->cam_mode != HM_CAM_CINEMA) {
                g->cam_mode = HM_CAM_CINEMA;
                g->cam_placed = false;
            }
        }
        if (g->slow_active) {
            if (!g->skier.airborne) g->slow_after -= dt;
            if (!may || g->slow_after <= 0.0f) {
                if (g->cam_mode == HM_CAM_CINEMA && g->slow_prev_cam != HM_CAM_CINEMA) {
                    g->cam_mode = g->slow_prev_cam;
                    g->cam_placed = false;
                }
                g->slow_active = false;
            }
        }
        float want_ts = (g->slow_active && g->skier.airborne) ? 0.35f : 1.0f;
        float ts_rate = (want_ts < g->time_scale) ? 10.0f : 5.0f;
        g->time_scale += (want_ts - g->time_scale) * (1.0f - expf(-ts_rate * dt));
        if (fabsf(g->time_scale - want_ts) < 0.005f || (!g->slow_mo_jumps && !g->slow_active)) {
            g->time_scale = want_ts;
        }
    }
    float sim_dt = g->paused ? 0.0f : (dt * g->time_scale);
    if (!g->paused) g->time_sec += sim_dt;

    memset(&g->sfx, 0, sizeof(g->sfx));
    g->context_prompt[0] = '\0';

    /* The sun where the weather has it, and the ridges' shadows under it: moved at once, as in the browser (`stepRidge`). */
    hm_vec3 want_sun = hm_v3_norm(g->weather == HM_WX_EVENING ? EVENING_SUN : DAY_SUN);
    if (fabsf(want_sun.y - g->sun_dir.y) > 1e-4f) {
        g->sun_dir = want_sun;
        hm_slice_build_ridge_shade(&g->slice, g->sun_dir);
        g->sun_serial++;
    }

    /* Smoothly blend exact 4-state browser weather: Clear (0), Snowfall (overcast 0.45), Whiteout (gale 1.0), Night (1.0) */
    float want_night    = (g->weather == HM_WX_NIGHT) ? 1.0f : 0.0f;
    float want_whiteout = (g->weather == HM_WX_WHITEOUT) ? 1.0f : (g->weather == HM_WX_SNOW ? 0.45f : 0.0f);
    g->night_amt    = hm_lerpf(g->night_amt, want_night, 1.0f - expf(-2.4f * dt));
    g->whiteout_amt = hm_lerpf(g->whiteout_amt, want_whiteout, 1.0f - expf(-2.4f * dt));

    g->frame_index++;
    float aspect = viewport_h > 1.0f ? (viewport_w / viewport_h) : 1.6f;
    float fovy_rad = g->fovy_deg * (float)(M_PI / 180.0);
    g->proj_scale_y = (viewport_h > 64.0f ? viewport_h : 900.0f) / (2.0f * tanf(fovy_rad * 0.5f));

    /* ==================== MODE A: UNDERGROUND DUNGEON / DEEPS / ICE ESCAPE ==================== */
    if (g->dungeon.mode != HM_CAVE_NONE) {
        bool captive_freed = false, deeps_switch = false;
        bool is_ice = (g->dungeon.mode == HM_CAVE_ICE_ESCAPE);
        float aim_x = g->dungeon.px, aim_z = g->dungeon.pz;
        bool has_aim = !is_ice && in->mouse_in_window &&
                       raycast_plane_y(&g->inv_view_proj, g->cam_pos, in->mouse_ndc_x, in->mouse_ndc_y, g->dungeon.py + 0.05f, &aim_x, &aim_z);
        bool atk = in->fire || in->jump || (!is_ice && in->mouse_left_down);
        bool walk_to = (!is_ice && in->mouse_right_down);
        if (atk && !g->paused) g->anim.swing_timer = 1.0f;
        bool burst = false;
        if (!g->paused) {
            burst = hm_dungeon_step(&g->dungeon, &g->score, &g->combat,
                                         in->left, in->right, in->forward, in->stand_tall,
                                         in->brake, in->dodge, in->interact, atk,
                                         has_aim, aim_x, aim_z, walk_to,
                                         sim_dt, &g->sfx.boom, &g->sfx.loot, &captive_freed, &deeps_switch);
            if (captive_freed) hm_village_add_freed_captive(&g->village, &g->world, &g->slice);
        }
        if (g->dungeon.prompt[0]) snprintf(g->context_prompt, sizeof(g->context_prompt), "%s", g->dungeon.prompt);

        {
            hm_anim_pose_in dap;
            memset(&dap, 0, sizeof(dap));
            dap.on_foot = !is_ice;
            dap.armed = !is_ice;
            dap.weapon_kind = (int)g->combat.weapon;
            dap.swing_active = (g->anim.swing_timer > 0.1f);
            dap.swing_phase = 1.0f - g->anim.swing_timer;
            dap.swing_side = 1.0f;
            dap.speed = is_ice ? g->dungeon.ice_speed : g->dungeon.move_speed;
            dap.lean_s = g->dungeon.ice_bank;
            dap.time_sec = g->time_sec;
            dap.dt = dt;
            hm_anim_eval(&g->anim, &dap);
        }

        /* Emit glowing red wind-up telegraph rings under dungeon foes (`windRings` in `slope.ts` L9369)! */
        g->spectacle.dyn_prop_count = 0;
        for (int gi = 0; gi < g->dungeon.guard_count && g->spectacle.dyn_prop_count < HM_MAX_SPEC_PROPS; gi++) {
            const hm_dguard *gd = &g->dungeon.guards[gi];
            if (gd->alive && gd->windup > 0.02f) {
                float rad = (1.7f - 0.9f * gd->windup) * 1.45f;
                g->spectacle.dyn_props[g->spectacle.dyn_prop_count++] = (hm_dyn_prop){
                    gd->x, gd->y + 0.08f, gd->z, rad, 0.08f, rad, g->time_sec * 4.0f, 0.0f,
                    1.0f, 0.22f, 0.12f, 2.4f
                };
            }
        }
        if (g->dungeon.boss_alive && g->dungeon.boss_windup > 0.02f && g->spectacle.dyn_prop_count < HM_MAX_SPEC_PROPS) {
            float rad = (1.7f - 0.9f * g->dungeon.boss_windup) * 2.4f;
            g->spectacle.dyn_props[g->spectacle.dyn_prop_count++] = (hm_dyn_prop){
                g->dungeon.boss_x, g->dungeon.boss_y + 0.10f, g->dungeon.boss_z, rad, 0.10f, rad, g->time_sec * 3.5f, 0.0f,
                1.0f, 0.18f, 0.08f, 2.8f
            };
        }

        if (deeps_switch) {
            hm_game_reset_run(g, g->active_run + 1);
            return;
        }
        if (burst) {
            hm_dungeon_exit_to_slope(&g->dungeon, &g->slice,
                                     &g->skier.x, &g->skier.y, &g->skier.z,
                                     &g->skier.heading, &g->skier.speed, &g->skier.vy, &g->skier.airborne);
            g->skier.on_foot = false; g->skier.fallen = false;
            g->skier.facing = g->skier.ski_yaw = g->skier.heading; g->skier.tuck_amt = g->skier.tall_amt = 0.0f;
            flung(g, sinf(g->skier.heading) * g->skier.speed, g->skier.vy, cosf(g->skier.heading) * g->skier.speed);
            g->sfx.trick_chime = true;
        } else {
            float sh = g->dungeon.shake * 0.14f;
            float jx = sinf(g->time_sec * 47.0f) * sh, jy = cosf(g->time_sec * 53.0f) * sh;
            if (is_ice) {
                /* High-speed chase view down the banked ice escape tunnel */
                g->fovy_deg = hm_lerpf(g->fovy_deg, 58.0f, 1.0f - expf(-6.0f * dt));
                g->cam_pos = hm_v3(g->dungeon.px - sinf(g->dungeon.pyaw) * 6.5f + jx,
                                   g->dungeon.py + 2.8f + jy,
                                   g->dungeon.pz - cosf(g->dungeon.pyaw) * 6.5f);
                g->cam_target = hm_v3(g->dungeon.px + sinf(g->dungeon.pyaw) * 14.0f,
                                      g->dungeon.py + 1.4f,
                                      g->dungeon.pz + cosf(g->dungeon.pyaw) * 14.0f);
                g->cam_yaw = g->dungeon.pyaw;
            } else {
                /* Exact browser Isometric Overhead Dungeon Camera (`ISO = { pitch: 56°, far: 18, fov: 38° }` in `slope.ts` L10054!) */
                const float pitch = 56.0f * (float)M_PI / 180.0f;
                float d_iso = 18.0f * hm_clampf(g->cam_dist_mult, 0.65f, 1.75f);
                float iy = g->dungeon.iso_yaw;
                hm_vec3 want_tgt = hm_v3(g->dungeon.px, g->dungeon.py + 1.0f, g->dungeon.pz);
                g->cam_follow.x = hm_lerpf(g->cam_follow.x, want_tgt.x, 1.0f - expf(-9.0f * dt));
                g->cam_follow.y = hm_lerpf(g->cam_follow.y, want_tgt.y, 1.0f - expf(-9.0f * dt));
                g->cam_follow.z = hm_lerpf(g->cam_follow.z, want_tgt.z, 1.0f - expf(-9.0f * dt));
                g->cam_target = g->cam_follow;
                g->cam_pos = hm_v3(
                    g->cam_target.x - sinf(iy) * d_iso * cosf(pitch) + jx,
                    g->cam_target.y + d_iso * sinf(pitch) + jy,
                    g->cam_target.z - cosf(iy) * d_iso * cosf(pitch)
                );
                g->cam_yaw = iy;
                g->fovy_deg = hm_lerpf(g->fovy_deg, 38.0f, 1.0f - expf(-6.0f * dt));
            }
            float d_fovy = g->fovy_deg * (float)(M_PI / 180.0);
            hm_mat4 proj_unjit = hm_mat4_perspective_metal(d_fovy, aspect, 0.3f, 450.0f);
            hm_mat4 proj = proj_unjit;
            apply_taa_jitter(g, &proj, viewport_w, viewport_h);
            hm_mat4 view = hm_mat4_look_at(g->cam_pos, g->cam_target, hm_v3(0.0f, 1.0f, 0.0f));
            hm_mat4 cur_unjit = hm_mat4_mul(proj_unjit, view);
            g->prev_unjittered_vp = (g->prev_vp_valid && !g->paused) ? g->unjittered_vp : cur_unjit;
            g->unjittered_vp = cur_unjit;
            g->inv_unjittered_vp = hm_mat4_invert(cur_unjit);
            g->prev_vp_valid = !g->paused;
            g->proj_near = 0.3f;
            g->proj_far  = 450.0f;
            hm_vec3 d_subj = hm_v3(g->dungeon.px, g->dungeon.py + 1.0f, g->dungeon.pz);
            g->focus_dist = fmaxf(3.0f, hm_v3_len(hm_v3_sub(g->cam_pos, d_subj)));
            g->blur_shutter = g->paused ? 0.0f : (hm_clampf((1.0f / 60.0f) / fmaxf(dt, 1e-3f), 0.005f, 3.0f) * g->blur_level);
            g->view_proj = hm_mat4_mul(proj, view);
            g->inv_view_proj = hm_mat4_invert(g->view_proj);
            return;
        }
    }

    /* ==================== MODE B: OUTDOOR ALPINE MOUNTAIN & VILLAGE ==================== */
    hm_skier *sk = &g->skier;
    sk->land_impulse = 0.0f;
    if (sk->grace_timer > 0.0f) sk->grace_timer = fmaxf(0.0f, sk->grace_timer - sim_dt);
    bool landed_this_frame = false;
    float landing_blow = 0.0f;
    float prev_down_s = sk->down_s;

    /* Determine effective controls (Human vs Autonomous Demo Pilot — exact `slope.ts` keyboard + mouse/touchpad + Iso!) */
    bool eff_left = in->left, eff_right = in->right, eff_fwd = in->forward, eff_tall = in->stand_tall;
    /* Browser desktop: Left Click brakes when unarmed (`aim.brake`), fires when armed (`firing`)! */
    bool mouse_brake = (g->mouse_steer && !g->combat.enabled && !sk->on_foot && in->mouse_left_down);
    bool eff_brake = in->brake || mouse_brake || g->camp_stopping;
    /* Browser desktop: [Z] holds skate boost (`holdSkate`), and [Space] skates when unarmed or fires when armed! */
    bool eff_jump = in->skate_hold || (in->jump && !g->combat.enabled);
    bool eff_fire = in->fire || (g->combat.enabled && (in->jump || in->mouse_left_down));
    bool eff_grab = in->grab, eff_barrel = in->barrel_roll;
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
    } else if (g->cam_mode == HM_CAM_ISO && !sk->on_foot && !sk->fallen) {
        /* Exact `askIso` (`slope.ts` L6338-6359): screen-relative steering while skiing in Isometric View! */
        float sx = (in->right ? 1.0f : 0.0f) - (in->left ? 1.0f : 0.0f);
        float sy = (in->forward ? 1.0f : 0.0f) - (in->stand_tall ? 1.0f : 0.0f);
        if (fabsf(sx) < 0.01f && fabsf(sy) < 0.01f) {
            if (g->mouse_steer && in->mouse_aim_active && in->mouse_in_window) {
                /* Project skier onto screen and measure pointer vector from skier, compensating for ISO pitch foreshortening! */
                const float *vp = g->view_proj.m;
                float cx = vp[0] * sk->x + vp[4] * sk->y + vp[8]  * sk->z + vp[12];
                float cy = vp[1] * sk->x + vp[5] * sk->y + vp[9]  * sk->z + vp[13];
                float cw = vp[3] * sk->x + vp[7] * sk->y + vp[11] * sk->z + vp[15];
                float sk_nx = (fabsf(cw) > 1e-4f) ? (cx / cw) : 0.0f;
                float sk_ny = (fabsf(cw) > 1e-4f) ? (cy / cw) : 0.0f;
                float vw = fmaxf(viewport_w, 1.0f), vh = fmaxf(viewport_h, 1.0f);
                float dx = (in->mouse_ndc_x - sk_nx) * 0.5f * vw;
                float dy = (in->mouse_ndc_y - sk_ny) * 0.5f * vh / sinf(56.0f * (float)M_PI / 180.0f);
                float l = hypotf(dx, dy);
                float reach = hm_clampf(0.30f * fminf(vw, vh), 120.0f, 340.0f);
                if (l > 0.12f * reach) { sx = dx / l; sy = dy / l; }
            } else if (hypotf(in->steer_axis, in->steer_y_axis) > 0.12f) {
                sx = in->steer_axis;
                sy = in->steer_y_axis;
            }
        }
        float amt = fminf(1.0f, hypotf(sx, sy));
        if (amt > 0.12f) {
            hm_vec3 cdir = hm_v3_sub(g->cam_target, g->cam_pos);
            float cl = hypotf(cdir.x, cdir.z);
            float ux = (cl > 1e-4f) ? (cdir.x / cl) : sinf(g->cam_yaw);
            float uz = (cl > 1e-4f) ? (cdir.z / cl) : cosf(g->cam_yaw);
            float rx = -uz, rz = ux;
            float gx = ux * sy + rx * sx, gz = uz * sy + rz * sx;
            float want_hdg = atan2f(gx, gz);
            float sh = wrap_angle(want_hdg - sk->heading);
            float ash = fabsf(sh);
            const float c_ang = 24.0f * (float)M_PI / 180.0f;
            const float e_ang = 40.0f * (float)M_PI / 180.0f;
            const float s_ang = 80.0f * (float)M_PI / 180.0f;
            const float t_ang = 10.0f * (float)M_PI / 180.0f;
            float sharp = (ash < c_ang) ? (0.68f * (ash / c_ang))
                        : (ash < e_ang) ? (0.68f + 0.12f * ((ash - c_ang) / (e_ang - c_ang)))
                        : (0.80f + 0.20f * smooth01((ash - e_ang) / (s_ang - e_ang)));
            target_ask_x = -(sh >= 0.0f ? 1.0f : -1.0f) * sharp;
            target_ask_y = amt * (1.0f - smooth01(ash / t_ang));
        }
    } else {
        bool keyed = in->left || in->right || in->forward || in->stand_tall;
        if (in->left != in->right) sk->held_turn += sim_dt;
        else sk->held_turn = 0.0f;
        /* Exact `pushed = 0.62 + 0.38 * smooth((held - 0.5) / 1.3)` from `slope.ts` L3335 */
        float pushed = 0.62f + 0.38f * smooth01((sk->held_turn - 0.5f) / 1.3f);
        if (keyed) {
            target_ask_x = ((in->right ? 1.0f : 0.0f) - (in->left ? 1.0f : 0.0f)) * pushed;
            target_ask_y = (in->forward ? 1.0f : 0.0f) - (in->stand_tall ? 1.0f : 0.0f);
        } else if (fabsf(in->steer_axis) > 0.05f || fabsf(in->steer_y_axis) > 0.05f) {
            target_ask_x = hm_clampf(in->steer_axis, -1.0f, 1.0f);
            target_ask_y = hm_clampf(in->steer_y_axis, -1.0f, 1.0f);
        } else if (g->mouse_steer && in->mouse_aim_active && in->mouse_in_window) {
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
                    sk->speed = launch_spd;
                    flung(g, sy * launch_spd, 22.0f, cy * launch_spd);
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
            /* Exact browser screen-relative on-foot movement (`stepFoot` + `FOOT` + `DODGE` in `slope.ts` L9099, L9588, L10108) */
            float sx = (in->right ? 1.0f : 0.0f) - (in->left ? 1.0f : 0.0f);
            float sy = (in->forward ? 1.0f : 0.0f) - (in->stand_tall ? 1.0f : 0.0f);
            if (fabsf(sx) < 0.01f && fabsf(sy) < 0.01f && hypotf(in->steer_axis, in->steer_y_axis) > 0.12f) {
                sx = in->steer_axis; sy = in->steer_y_axis;
            }
            float iy = g->cam_yaw;
            float mx = sinf(iy) * sy - cosf(iy) * sx;
            float mz = cosf(iy) * sy + sinf(iy) * sx;
            float mlen = hypotf(mx, mz);
            bool mouse_walk = (in->mouse_right_down || (in->mouse_left_down && !g->combat.enabled));
            if (mlen < 0.01f && mouse_walk && in->mouse_in_window) {
                float wx = sk->x, wz = sk->z;
                if (raycast_plane_y(&g->inv_view_proj, g->cam_pos, in->mouse_ndc_x, in->mouse_ndc_y, sk->y + 0.1f, &wx, &wz)) {
                    float dx = wx - sk->x, dz = wz - sk->z;
                    float dl = hypotf(dx, dz);
                    if (dl > 0.3f) { mx = dx / dl; mz = dz / dl; mlen = 1.0f; }
                }
            }
            sk->dodge_left = fmaxf(0.0f, sk->dodge_left - sim_dt);
            sk->dodge_cool = fmaxf(0.0f, sk->dodge_cool - sim_dt);
            if (in->dodge && sk->dodge_cool <= 0.0f) {
                sk->dodge_left = 0.24f;
                sk->dodge_cool = 1.04f;
                if (mlen > 0.01f) { sk->dodge_dx = mx / mlen; sk->dodge_dz = mz / mlen; }
                else { sk->dodge_dx = -sinf(sk->heading); sk->dodge_dz = -cosf(sk->heading); }
            }
            bool horse_foot = (g->rider_kind == HM_RIDER_HORSE);
            float walk_spd = horse_foot ? 2.0f : 1.9f;
            float run_spd  = horse_foot ? 4.2f : 4.4f;
            float amt = fminf(1.0f, mlen);
            float goal_spd = amt * (in->brake ? walk_spd : run_spd);
            sk->speed += (goal_spd - sk->speed) * ease_rate(sim_dt, goal_spd > sk->speed ? 10.0f : 14.0f);
            float was_h = sk->heading;
            if (sk->dodge_left > 0.0f) {
                sk->speed = 9.5f;
                sk->vx = sk->dodge_dx * sk->speed;
                sk->vz = sk->dodge_dz * sk->speed;
                sk->heading = atan2f(sk->dodge_dx, sk->dodge_dz);
            } else if (mlen > 0.01f) {
                mx /= mlen; mz /= mlen;
                float want_h = atan2f(mx, mz);
                sk->heading = wrap_angle(sk->heading + hm_clampf(wrap_angle(want_h - sk->heading), -14.0f * sim_dt, 14.0f * sim_dt));
                sk->vx = mx * sk->speed;
                sk->vz = mz * sk->speed;
            } else {
                sk->vx *= expf(-14.0f * sim_dt);
                sk->vz *= expf(-14.0f * sim_dt);
            }
            float turn_now = (sim_dt > 1e-4f) ? (wrap_angle(sk->heading - was_h) / sim_dt / 3.0f) : 0.0f;
            sk->foot_turn += (turn_now - sk->foot_turn) * ease_rate(sim_dt, 8.0f);
            sk->facing  = sk->heading;
            sk->ski_yaw = sk->heading;
            sk->ski_rel = 0.0f;
            sk->x += sk->vx * sim_dt;
            sk->z += sk->vz * sim_dt;
            float fl = hm_world_floor(&g->world, sk->x, sk->z, hm_slice_height(&g->slice, sk->x, sk->z));
            sk->y = (fabsf(fl - sk->y) > 1.0f) ? fl : (sk->y + (fl - sk->y) * ease_rate(sim_dt, 18.0f));

            float foot_r = horse_foot ? 0.62f : 0.35f;
            hm_hit_info hh = hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, foot_r, true);
            if (hh.hit) {
                sk->x += hh.nx * hh.into;
                sk->z += hh.nz * hh.into;
                /* (Pushed off a wall from within, still on its boards; and no leap up onto them from without, only the ease above.) */
                if (hm_world_floor(&g->world, sk->x, sk->z, -1e9f) < -1e8f) sk->y = hm_slice_height(&g->slice, sk->x, sk->z);
            }
            sk->ground_n = hm_v3(0.0f, 1.0f, 0.0f);
            sk->lean_angle = 0.0f; sk->tuck_amt = 0.0f; sk->tall_amt = 0.0f; sk->absorb = 0.0f; sk->skid = 0.0f; sk->airborne = false;
            sk->vis_spin = 0.0f; sk->vis_flip = 0.0f; sk->vis_roll = 0.0f; sk->vis_pitch = 0.0f; sk->vis_cork = 0.0f;
            sk->g180_shift_x = 0.0f; sk->g180_shift_z = 0.0f; sk->g180_lift = 0.0f; sk->g180_press = 0.0f;
        } else {
            /* Fixed 120 Hz substepping (`STEP = 1/120` in `game/slope.ts`) so kicker takeoff, carving & landings are 100% frame-rate independent! */
            const float G = 9.81f;
            const float TURN = 6.2831853f;
            const float SPIN_RATE = 1.9f, FLIP_RATE = 1.3f, TRICK_END = 0.42f, SLOWEST = 0.2f, HOLD = 0.6f;
            const float SUB_STEP = 1.0f / 120.0f;
            g->phys_accum = fminf(g->phys_accum + sim_dt, SUB_STEP * 12.0f);
            int substeps = 0;
            while (g->phys_accum >= SUB_STEP && substeps < 12) {
                g->phys_accum -= SUB_STEP;
                substeps++;
                float sdt = SUB_STEP;

                /* Exact `askRide()` (`slope.ts` L6126-6157): Speed Check + Auto-Planned Kicker Tricks when `!tricks_by_hand`! */
                float sub_tx = target_ask_x;
                float sub_ty = target_ask_y;
                bool  sub_brake = eff_brake;
                bool checking = too_fast_for_kicker(g);
                if (checking) {
                    sub_brake = true;
                    if (sk->checking_kicker >= 0 && sk->checking_kicker != sk->told_kicker) {
                        sk->told_kicker = sk->checking_kicker;
                        hm_score_banner(&g->score, "Speed check", "too fast for the kicker ahead", 1.2f);
                    }
                }
                if (sk->airborne) {
                    if (sk->plan.active && !sk->plan.in_air) sk->plan.in_air = true;
                    if (sk->plan.active && sk->plan.in_air) {
                        ask_in_air(&sk->plan, sk, &g->score, &sub_tx, &sub_ty);
                    }
                } else {
                    if (sk->plan.active && sk->plan.in_air) {
                        sk->plan.active = false;
                        sk->plan.in_air = false;
                    }
                    if (!g->tricks_by_hand && !g->demo_mode) {
                        if (sk->plan.active) {
                            int ki = sk->plan.kicker_idx;
                            if (ki < 0 || ki >= g->world.kicker_count) {
                                sk->plan.active = false;
                            } else {
                                const hm_kicker *k = &g->world.kickers[ki];
                                float rx = sk->x - k->x, rz = sk->z - k->z;
                                float to_lip = k->length * 0.5f - (rx * k->dir_x + rz * k->dir_z);
                                float off = rx * k->dir_z - rz * k->dir_x;
                                float side_w = 1.2f * (k->length / 7.0f);
                                if (to_lip < -0.5f || fabsf(off) > k->width * 0.5f + side_w + 0.6f) {
                                    sk->plan.active = false;
                                } else {
                                    bool sx = false, sy = false;
                                    float ox = 0.0f, oy = 0.0f;
                                    ask_at_lip(&sk->plan, to_lip / fmaxf(sk->speed, 1.0f), &sx, &ox, &sy, &oy);
                                    if (sx) sub_tx = ox;
                                    if (sy) sub_ty = oy;
                                }
                            }
                        } else if (!checking) {
                            float to_lip = 0.0f;
                            int ki = kicker_ahead(g, &to_lip);
                            if (ki >= 0) pick_planned_trick(g, ki, to_lip / fmaxf(sk->speed, 1.0f));
                        }
                    } else {
                        sk->plan.active = false;
                    }
                }

                sub_tx = weave_now(g, sub_tx, !g->demo_mode && !sk->airborne && !sk->plan.active, (g->rider_kind == HM_RIDER_SKIER) ? 0.35f : 0.60f, sdt);
                /* Exact `easeAsk` from `slope.ts` L3114-3117 */
                {
                    /* (Quicker over from one edge to the other than out to the end of a turn, by hand.) */
                    bool over = sub_tx * sk->ask_x < 0.0f && !g->demo_mode && !sk->plan.active;
                    sk->ask_x += (sub_tx - sk->ask_x) * ease_rate(sdt, over ? 12.0f : 8.0f);
                }
                sk->ask_y += (sub_ty - sk->ask_y) * ease_rate(sdt, 8.0f);
                sk->tuck_amt += (fmaxf(0.0f,  sk->ask_y) - sk->tuck_amt) * ease_rate(sdt, 4.0f);
                sk->tall_amt += (fmaxf(0.0f, -sk->ask_y) - sk->tall_amt) * ease_rate(sdt, 4.0f);

                if (sk->airborne) {
                    /* ==================== EXACT `stepAir(dt)` FROM `game/slope.ts` L5101 ==================== */
                    sk->air_time += sdt;
                    float vm = sqrtf(sk->vx * sk->vx + sk->vy * sk->vy + sk->vz * sk->vz);
                    sk->vy -= G * sdt;
                    /* Exact aerodynamic drag in mid-air (`-0.004 * v * dt`) */
                    float air_drag = 1.0f - 0.004f * vm * sdt;
                    sk->vx *= air_drag; sk->vy *= air_drag; sk->vz *= air_drag;
                    sk->x += sk->vx * sdt;
                    sk->y += sk->vy * sdt;
                    sk->z += sk->vz * sdt;
                    sk->x = hm_clampf(sk->x, g->cdlod.world_x0 + 64.0f, g->cdlod.world_x1 - 64.0f);
                    sk->z = hm_clampf(sk->z, g->cdlod.world_z0 + 64.0f, g->cdlod.world_z1 - 64.0f);
                    sk->speed = hypotf(sk->vx, sk->vz);
                    if (sk->speed > 0.5f) sk->heading = atan2f(sk->vx, sk->vz);
                    /* Exact `ride.facing += wrapAngle(ride.way + switched() - ride.facing) * ease(dt, 6)` (`slope.ts` L5432) */
                    float air_sw = sk->riding_switch ? (float)M_PI : 0.0f;
                    sk->facing  = wrap_angle(sk->facing + wrap_angle(sk->heading + air_sw - sk->facing) * ease_rate(sdt, 6.0f));
                    sk->ski_yaw = sk->facing;
                    sk->ski_rel = wrap_angle(sk->heading + air_sw - sk->facing);
                    sk->flick_l = 0.0f; sk->flick_r = 0.0f;
                    sk->g180_shift_x = 0.0f; sk->g180_shift_z = 0.0f; sk->g180_lift = 0.0f; sk->g180_press = 0.0f;

                    /* Mid-air tree / house crash check */
                    float body_r = (g->rider_kind == HM_RIDER_SKIER) ? 0.35f : 0.60f;
                    hm_hit_info th = hm_world_collide_tree(&g->world, sk->x, sk->z, body_r);
                    if (th.hit && sk->y < hm_slice_height(&g->slice, sk->x, sk->z) + 5.0f && !g->demo_mode) {
                        /* (Past a trunk only grazed, as on the snow.) */
                        float w = -(sk->vx * th.nx + sk->vz * th.nz);
                        if (w > TREE_HARD && w > TREE_STRAIGHT * sk->speed) { trigger_crash(g, "flew into a tree"); goto post_physics; }
                    }
                    hm_hit_info hh = hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, body_r, false);
                    if (hh.hit && !g->demo_mode) {
                        /* (Thrown going hard into its wall, or down on its roof; else along it.) */
                        float w = -(sk->vx * hh.nx + sk->vz * hh.nz);
                        if (w > TREE_HARD || hh.into > 1.5f) { trigger_crash(g, "flew into a house"); goto post_physics; }
                        sk->x += hh.nx * hh.into; sk->z += hh.nz * hh.into;
                        if (w > 0.0f) { sk->vx += hh.nx * w; sk->vz += hh.nz * w; }
                    }

                    float left = time_to_snow(g, hm_v3(sk->x, sk->y, sk->z), hm_v3(sk->vx, sk->vy, sk->vz));
                    sk->air_left = left;
                    float grab_max = fmaxf(sk->air_style[0], sk->air_style[1]);
                    float made = (!sk->air_done || (sk->air_spin_to == 0.0f && sk->air_flip_to == 0.0f && sk->air_roll_to == 0.0f))
                               ? 0.0f : smooth01((sk->air_time - sk->air_done_t - 0.12f - 0.2f * grab_max) / 0.3f);
                    sk->air_open = (sk->air_kind == HM_AIR_HOP) ? 0.0f : fmaxf(1.0f - smooth01(left / 0.4f), made);

                    /* Exact continuous 4 Styles / Grabs (`slope.ts` L5128-5136 + Q key) */
                    bool want_grab_xy = (sk->air_time > 0.12f && sk->ask_y > 0.35f && fabsf(sk->ask_x) > 0.45f);
                    bool want_down    = (sk->air_time > 0.12f && sk->ask_y < -0.5f);
                    bool want_straight = (want_down && sk->air_kind == HM_AIR_AIR && sk->air_spin_to == 0.0f);
                    float want_s[6] = {
                        ((want_grab_xy && sk->ask_x < 0.0f) || (eff_grab && sk->air_time > 0.12f)) ? 1.0f : 0.0f,
                        (want_grab_xy && sk->ask_x > 0.0f) ? 1.0f : 0.0f,
                        (want_straight && fabsf(sk->ask_x) <= 0.45f) ? 1.0f : 0.0f,
                        /* (A front flip by hand is thrown by the same pull: laid out only by one held on.) */
                        (want_down && sk->air_kind == HM_AIR_FLIP && !(sk->air_hand && sk->air_front && sk->air_time < sk->air_front_at + 0.55f)) ? 1.0f : 0.0f,
                        (want_straight && sk->ask_x < -0.45f) ? 1.0f : 0.0f,
                        (want_straight && sk->ask_x >  0.45f) ? 1.0f : 0.0f
                    };
                    int best_live_grab = 0;
                    float best_live_val = 0.25f;
                    for (int si = 0; si < 6; si++) {
                        sk->air_style[si] += (want_s[si] * (1.0f - sk->air_open) - sk->air_style[si]) * ease_rate(sdt, 7.0f);
                        if (sk->air_style[si] > 0.6f) sk->air_held[si] += sdt;
                        if (sk->air_style[si] > best_live_val) { best_live_val = sk->air_style[si]; best_live_grab = si + 1; }
                    }
                    g->score.grab_kind = best_live_grab;
                    g->score.grab_held = (best_live_grab != 0);

                    /* Manual-mode ("by hand") late spin catch, mid-air barrel roll, and hold-to-double flips/corks (`slope.ts` L5144-5176) */
                    int halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
                    if (sk->air_hand && sk->air_kind == HM_AIR_AIR && !sk->air_holding && sk->air_time < 0.3f && fabsf(sk->ask_x) > HOLD && fabsf(sk->ask_y) < 0.35f && halves <= 1) {
                        float dir = (sk->ask_x > 0.0f) ? -1.0f : 1.0f;
                        if (sk->air_spin_dir == 0.0f) { sk->air_spin_dir = dir; sk->air_spin_to = dir * (float)M_PI; sk->air_done = false; }
                        if (sk->air_spin_dir == dir) sk->air_holding = true;
                    }
                    if (sk->air_kind == HM_AIR_AIR && sk->air_spin_dir == 0.0f && sk->air_flip_to == 0.0f && sk->air_roll_to == 0.0f &&
                        ((sk->air_hand && sk->air_time >= 0.3f && fabsf(sk->ask_x) > HOLD && fabsf(sk->ask_y) < 0.35f && sk->air_style[2] < 0.3f) || eff_barrel) &&
                        left - 0.4f >= 0.75f) {
                        sk->air_kind = HM_AIR_ROLL;
                        sk->air_roll_at = sk->air_time;
                        sk->air_roll_to = (sk->ask_x >= 0.0f ? 1.0f : -1.0f) * TURN;
                        sk->air_roll_for = fminf(left - 0.4f, 2.4f);
                        sk->air_done = false;
                    }

                    /* A front flip by hand: a flight pulled down hard within the half second off the lip; pulled to a side too, a misty 540 */
                    if (sk->air_hand && sk->air_kind == HM_AIR_FLIGHT && sk->air_time > 0.06f && sk->air_time < 0.55f && sk->ask_y < -0.4f) {
                        bool misty = fabsf(sk->ask_x) > 0.45f;
                        if (left > (misty ? 1.4f : 1.15f)) {
                            sk->air_kind = HM_AIR_FLIP;
                            sk->air_front = true;
                            sk->air_front_at = sk->air_time;
                            sk->air_flown = smooth01(sk->air_time / 0.3f);
                            sk->air_flip_to = TURN;
                            sk->air_done = false;
                            if (misty) {
                                sk->air_spin_dir = (sk->ask_x > 0.0f) ? -1.0f : 1.0f;
                                sk->air_spin_to = sk->air_spin_dir * 3.0f * (float)M_PI;
                            }
                        }
                    }
                    if (sk->air_kind != HM_AIR_FLIGHT) sk->air_flown *= 1.0f - ease_rate(sdt, 9.0f);

                    /* Hold-to-chain 180-degree spin increments (180 -> 360 -> 540 -> 720 -> 900!) */
                    if (sk->air_holding) {
                        sk->air_holding = (sk->ask_x * -sk->air_spin_dir > HOLD) && (sk->ask_y < 0.35f || sk->air_time < 0.25f);
                        halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
                        if (sk->air_holding && fabsf(sk->air_spin_to - g->score.spin_rad) < (200.0f * (float)M_PI / 180.0f) && halves < 10) {
                            sk->air_spin_to += sk->air_spin_dir * (float)M_PI;
                        }
                    }
                    /* Hold tuck in Flip or Cork (by hand) to chain Double Backflip / Double Cork */
                    if (sk->air_hand && sk->air_kind == HM_AIR_FLIP) {
                        sk->air_flip_hold = (sk->air_time > 0.15f && sk->ask_y > HOLD);
                        int nflips = (int)floorf(fabsf(sk->air_flip_to) / TURN + 0.5f);
                        if (sk->air_flip_hold && fabsf(sk->air_flip_to - g->score.flip_rad) < (200.0f * (float)M_PI / 180.0f) && nflips < 2) {
                            sk->air_flip_to += sk->air_front ? TURN : -TURN;
                        }
                    } else if (sk->air_hand && sk->air_cork > 0.01f && sk->air_kind == HM_AIR_AIR) {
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
                    float quick = (1.0f + 0.45f * fmaxf(0.0f, sk->ask_y) - 0.1f * fmaxf(sk->air_style[3], sk->air_style[2]))
                                * (1.0f - 0.5f * sk->air_open);
                    float ramp_in = hm_clampf((sk->air_time + 0.08f) / 0.25f, 0.0f, 1.0f);

                    /* Advance flip, spin, and eased barrel roll toward targets */
                    float d_flip = sk->air_flip_to - g->score.flip_rad;
                    if (fabsf(d_flip) > 1e-4f) {
                        float step_f = FLIP_RATE * sk->air_rate_flip * TURN * sdt * quick * fminf(1.0f, 0.3f + fabsf(d_flip)) * ramp_in;
                        g->score.flip_rad += (d_flip > 0.0f ? 1.0f : -1.0f) * fminf(fabsf(d_flip), step_f);
                    }
                    float d_spin = sk->air_spin_to - g->score.spin_rad;
                    if (fabsf(d_spin) > 1e-4f) {
                        float step_s = SPIN_RATE * sk->air_rate_spin * TURN * sdt * quick * fminf(1.0f, 0.3f + fabsf(d_spin)) * ramp_in;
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

                    /* Exact `standAt(..., normalAt(x, z, 1.5), ..., a.nose * (1 - smooth(t / (0.75 * T))))` (`slope.ts` L5214) */
                    hm_vec3 air_n = normal_at_step(g, sk->x, sk->z, 1.5f);
                    float ne = ease_rate(sdt, 6.0f);
                    sk->ground_n = hm_v3_norm(hm_v3(
                        hm_lerpf(sk->ground_n.x, air_n.x, ne),
                        hm_lerpf(sk->ground_n.y, air_n.y, ne),
                        hm_lerpf(sk->ground_n.z, air_n.z, ne)
                    ));
                    sk->lean_angle = 0.0f;
                    /* Browser `rollTuck` (`slope.ts` L5437): tucks knees cleanly through the middle of a barrel roll */
                    float roll_u = (sk->air_roll_to != 0.0f) ? hm_clampf((sk->air_time - sk->air_roll_at) / fmaxf(sk->air_roll_for, 0.2f), 0.0f, 1.0f) : 0.0f;
                    sk->air_roll_tuck = (sk->air_roll_to != 0.0f) ? (0.9f * smooth01(roll_u / 0.25f) * (1.0f - smooth01((roll_u - 0.72f) / 0.28f))) : 0.0f;
                    sk->vis_cork  = sk->air_cork * (1.0f - sk->air_open); /* sign handled in shader `bodyTurn` from `spin >= 0` */
                    sk->vis_spin  = g->score.spin_rad;
                    sk->vis_flip  = g->score.flip_rad;
                    sk->vis_roll  = g->score.roll_rad;
                    sk->vis_pitch = sk->air_nose * (1.0f - smooth01(sk->air_time / fmaxf(0.75f * sk->air_T, 0.1f)));

                    /* Exact `land_()` check (`slope.ts` L3218-3270) */
                    float g1 = ground_with_kickers(g, sk->x, sk->z);
                    if (sk->y <= g1) {
                        hm_vec3 up = normal_at_step(g, sk->x, sk->z, 0.5f);
                        float into_v = sk->vx * up.x + sk->vy * up.y + sk->vz * up.z;
                        landing_blow = fmaxf(0.0f, -into_v);
                        float flip_short = fmaxf(fabsf(sk->air_flip_to - g->score.flip_rad), fabsf(sk->air_roll_to - g->score.roll_rad));
                        float spin_short = fabsf(sk->air_spin_to - g->score.spin_rad);
                        float far_m = hypotf(sk->x - sk->air_from_x, sk->z - sk->air_from_z);
                        float heavy = 14.0f;
                        float hard  = heavy + (sk->from_kicker ? 0.0f : 5.0f); /* `OFF_DROP.more = 5` */

                        sk->y = g1;
                        sk->airborne = false;
                        sk->knoll_after = g->time_sec + 3.0f;
                        sk->settle_spin = g->score.spin_rad - sk->air_spin_to;
                        sk->settle_flip = g->score.flip_rad - sk->air_flip_to;

                        /* How the landing went, between landed and fallen (`LANDED` in `slope.ts`): stomped, landed, or sketchy, saved over a second */
                        bool  natural = !sk->from_kicker;
                        float off = fmaxf(flip_short / (55.0f * (float)M_PI / 180.0f), spin_short / (75.0f * (float)M_PI / 180.0f));
                        bool  flip_falls = flip_short > (69.0f * (float)M_PI / 180.0f), spin_falls = spin_short > (93.0f * (float)M_PI / 180.0f);
                        bool  hard_falls = landing_blow > hard + (natural ? 0.0f : 1.4f);
                        if (!g->demo_mode && sk->grace_timer <= 0.0f && (flip_falls || spin_falls || hard_falls)) {
                            const char *why = hard_falls ? "landed too hard"
                                            : (flip_falls ? (sk->air_roll_to != 0.0f ? "short of the roll" : "short of the flip") : "short of the spin");
                            trigger_crash(g, why);
                            goto post_physics;
                        }
                        /* Keep tangential velocity along snow on landing (`along_ = v - up * into`) */
                        hm_vec3 along_v = hm_v3(sk->vx - up.x * into_v, sk->vy - up.y * into_v, sk->vz - up.z * into_v);
                        bool made_trick = (sk->air_spin_to != 0.0f || sk->air_flip_to != 0.0f || sk->air_roll_to != 0.0f || dominant_air_style(sk) != 0);
                        bool too_hard = landing_blow > (natural ? heavy : 13.4f);
                        bool sketchy  = !g->demo_mode && (off > 0.7f || too_hard);
                        bool stomped  = !sketchy && made_trick && off < 0.33f && landing_blow < 7.5f;
                        sk->settle_long = sk->settle_left = 0.25f + 0.3f * fminf(1.0f, off);
                        if (sketchy) {
                            float flip_left = sk->air_flip_to - g->score.flip_rad;
                            float lean_to = sk->air_spin_to - g->score.spin_rad;
                            if (lean_to == 0.0f) lean_to = sk->air_roll_to - g->score.roll_rad;
                            if (lean_to == 0.0f) lean_to = -sk->ask_x;
                            sk->save_big  = hm_clampf(fmaxf((off - 0.7f) / 0.55f, too_hard ? 0.35f + (landing_blow - 13.4f) / 5.0f : 0.0f), 0.35f, 1.0f);
                            sk->save_long = sk->save_left = 0.85f + 0.35f * sk->save_big;
                            sk->save_side = (lean_to < 0.0f) ? -1.0f : 1.0f;
                            sk->save_sat  = (fabsf(flip_left) > 0.21f) ? (flip_left > 0.0f ? 1.0f : -1.0f) : (too_hard ? 0.7f : 0.0f);
                        }
                        float keep = (natural && landing_blow > heavy) ? 0.78f : (sketchy && off > 0.7f) ? 0.87f : g->demo_mode ? (landing_blow > 9.0f ? 0.90f : 1.0f) : stomped ? 1.0f : 1.0f - 0.1f * smooth01((landing_blow - 7.5f) / 4.0f);
                        sk->speed = hm_v3_len(along_v) * keep;
                        if (hypotf(along_v.x, along_v.z) > 0.4f) sk->heading = atan2f(along_v.x, along_v.z);
                        /* Exact `ride.vy = risingHere()` (`slope.ts` L3246, L3302): prevents phantom bounce off steep landings! */
                        {
                            float gx_l = (ground_with_kickers(g, sk->x + 1.0f, sk->z) - ground_with_kickers(g, sk->x - 1.0f, sk->z)) * 0.5f;
                            float gz_l = (ground_with_kickers(g, sk->x, sk->z + 1.0f) - ground_with_kickers(g, sk->x, sk->z - 1.0f)) * 0.5f;
                            float rl = gx_l * sinf(sk->heading) + gz_l * cosf(sk->heading);
                            sk->vy = (sk->speed * rl) / sqrtf(1.0f + rl * rl);
                        }
                        sk->from_kicker = false;
                        sk->out_bump = hm_world_kicker_lift(&g->world, sk->x, sk->z, NULL);
                        sk->pop = 0.0f;

                        /* Exact browser `land_()` Trick Name, Points, Distance, Airtime & Flow Award! */
                        if (sk->air_kind != HM_AIR_HOP) {
                            format_trick_name(g, sk, sk->air_trick_name, sizeof(sk->air_trick_name));
                            int base_pts = ((int)roundf((float)compute_trick_points(sk, far_m) * (stomped ? 1.15f : sketchy ? 0.6f : 1.0f) / 10.0f)) * 10;
                            int total_pts = ((int)roundf((float)base_pts * fmaxf(1.0f, g->score.flow) / 10.0f)) * 10;
                            g->score.score += total_pts;
                            if (!sketchy) g->score.flow = hm_clampf(g->score.flow + 0.5f, 1.0f, 4.0f); /* (a sketchy one keeps it going, and adds nothing) */
                            g->score.flow_timer = 10.0f;
                            g->score.trick_meter = hm_clampf(g->score.trick_meter + 0.14f, 0.0f, 1.0f);
                            g->score.tricks_landed++;
                            g->score.gold += 2 + base_pts / 160;
                            bool by_hand_bonus = sk->air_hand && (sk->air_spin_to != 0.0f || sk->air_flip_to != 0.0f || sk->air_roll_to != 0.0f || dominant_air_style(sk) != 0);
                            char sub[128];
                            snprintf(sub, sizeof(sub), "%s+%d · %.0f m, %.1f s in the air%s  (%.1fx Flow)",
                                     stomped ? "stomped · " : sketchy ? "sketchy, just saved · " : "", total_pts, far_m, sk->air_time, by_hand_bonus ? " · by hand" : "", g->score.flow);
                            hm_score_banner(&g->score, sk->air_trick_name, sub, 2.6f);
                            g->sfx.trick_chime = true;
                        } else if (landing_blow > heavy && !g->demo_mode) {
                            hm_score_banner(&g->score, "A heavy landing", "off a drop · speed lost", 2.0f);
                        }

                        /* Toggle switch immediately inside `land_()` so `facing + vis_spin` is 100% continuous with ZERO snap! */
                        int landed_halves = (int)floorf(fabsf(sk->air_spin_to) / (float)M_PI + 0.5f);
                        if (landed_halves & 1) {
                            sk->riding_switch = !sk->riding_switch;
                            sk->facing = wrap_angle(sk->facing + (float)M_PI);
                        }
                        sk->ski_yaw   = sk->facing;
                        sk->ski_rel   = wrap_angle(sk->heading + (sk->riding_switch ? (float)M_PI : 0.0f) - sk->facing);
                        sk->vis_spin  = sk->settle_spin;
                        sk->vis_flip  = sk->settle_flip;
                        sk->vis_roll  = 0.0f;
                        sk->vis_pitch = 0.0f;
                        sk->vis_cork  = 0.0f;
                        sk->air_roll_tuck = 0.0f;
                        g->score.spin_rad = 0.0f;
                        g->score.flip_rad = 0.0f;
                        g->score.roll_rad = 0.0f;
                        g->score.grab_held = false;
                        g->score.grab_kind = 0;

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

                    bool braking = sub_brake || g->score.run_finished;
                    if (braking && sk->brake_amt < 0.05f) {
                        sk->brake_side = (fabsf(sk->lean_angle) > 0.05f) ? (sk->lean_angle >= 0.0f ? 1.0f : -1.0f) : 1.0f;
                    }
                    sk->brake_amt += ((braking ? 1.0f : 0.0f) - sk->brake_amt) * ease_rate(sdt, 6.0f);

                    /* Exact `carveOf(ask.x)` & skidded turn (`slope.ts` L2434, L5272-5274) */
                    float ax = fabsf(sk->ask_x);
                    float carve_x = sk->ask_x + (sk->ask_x >= 0.0f ? 1.0f : -1.0f) * hm_clampf(ax - CARVE_DEEP, 0.0f, SKID_FROM - CARVE_DEEP);
                    float skid_tgt = smooth01((ax - SKID_FROM) / (0.97f - SKID_FROM)) * (1.0f - sk->brake_amt);
                    sk->skid += (skid_tgt - sk->skid) * ease_rate(sdt, 5.0f);

                    /* (Saving a landing, its skis slow to answer; and past what its edges hold, `GRIP` in `slope.ts`, the turn no tighter.) */
                    float saving = (sk->save_left > 0.0f) ? smooth01(sk->save_left / fmaxf(sk->save_long, 0.1f)) * sk->save_big : 0.0f;
                    float turning = -carve_x * hm_clampf(sk->speed / 9.0f, 0.5f, 1.2f) * (1.0f - 0.45f * saving)
                                  * (1.0f - 0.35f * sk->tuck_amt) * (1.0f - sk->brake_amt) * (1.0f + 0.6f * sk->skid);
                    float pulls = sk->speed * fabsf(turning);
                    float gives = (pulls <= 20.0f) ? 1.0f : (20.0f + 16.0f * tanhf((pulls - 20.0f) / 16.0f)) / pulls;
                    turning *= gives;
                    sk->slip += (hm_clampf((1.0f - gives) * 2.4f, 0.0f, 1.0f) - sk->slip) * ease_rate(sdt, 8.0f);
                    sk->coil = fmaxf(sk->tuck_amt, sk->coil - 1.2f * sdt);
                    float pivot = (turning >= 0.0f ? 1.0f : -1.0f) * SKID_TURN * sk->skid;
                    sk->steer_rate = turning;
                    sk->heading = wrap_angle(sk->heading + turning * sdt);

                    /* Exact Piste Edge-Guard Assist (`slope.ts` L5281-5285) when `off_piste_on == false` */
                    const hm_run *cur_r = &g->slice.runs[g->active_run];
                    hm_vec2 run_t = { sinf(sk->heading), cosf(sk->heading) };
                    hm_run_frame(cur_r, sk->x, sk->z, sk->down_s, &sk->down_s, &sk->left_off, &run_t);
                    float lo = -12.0f, hi = 12.0f;
                    hm_run_edges(cur_r, sk->down_s, &lo, &hi);
                    if (!g->off_piste_on) {
                        float run_yaw = atan2f(run_t.x, run_t.y);
                        float way = wrap_angle(sk->heading - run_yaw);
                        float near_w = fminf(8.0f, (hi - lo) * 0.25f);
                        float across = sinf(way);
                        if ((sk->left_off > hi - near_w && across > 0.0f) || (sk->left_off < lo + near_w && across < 0.0f)) {
                            float to = (fabsf(way) <= (float)M_PI * 0.5f) ? 0.0f : (way >= 0.0f ? (float)M_PI : -(float)M_PI);
                            way += hm_clampf(to - way, -sdt * 2.2f, sdt * 2.2f);
                            sk->heading = wrap_angle(run_yaw + way);
                        }
                    }

                    /* Exact `shape180` Ground 180 animation (`Pop / Nose butter / Smooth / Tail butter`, `slope.ts` L3314-3323) */
                    float g180_side_on = 0.0f, g180_slow = 0.0f, g180_scrape = 0.0f;
                    sk->g180_rot = 0.0f; sk->g180_lift = 0.0f; sk->g180_pitch = 0.0f; sk->g180_sink = 0.0f;
                    sk->g180_press = 0.0f; sk->g180_shift_x = 0.0f; sk->g180_shift_z = 0.0f;
                    if (sk->g180_active) {
                        static const float g180_T[4] = { 0.62f, 1.05f, 0.85f, 1.05f };
                        sk->g180_t += sdt;
                        float dur = g180_T[sk->g180_kind & 3];
                        if (sk->g180_t >= dur) {
                            sk->facing = wrap_angle(sk->facing + sk->g180_dir * (float)M_PI);
                            sk->riding_switch = !sk->riding_switch;
                            sk->g180_active = false;
                            hm_score_add_points(&g->score, 90, 0.25f, sk->riding_switch ? "180 -> Switch!" : "180 -> Regular");
                        } else {
                            float p = sk->g180_t / dur;
                            if (sk->g180_kind == 0) {
                                float q = hm_clampf((p - 0.20f) / 0.62f, 0.0f, 1.0f);
                                float b1 = smooth01(p / 0.12f) * (1.0f - smooth01((p - 0.16f) / 0.08f));
                                float b2 = smooth01((p - 0.20f) / 0.12f) * (1.0f - smooth01((p - 0.68f) / 0.12f));
                                float b3 = smooth01((p - 0.78f) / 0.07f) * (1.0f - smooth01((p - 0.90f) / 0.10f));
                                sk->g180_rot   = smooth01((p - 0.24f) / 0.50f);
                                sk->g180_lift  = 0.34f * 4.0f * q * (1.0f - q);
                                sk->g180_pitch = (9.0f * (float)M_PI / 180.0f) * sinf((float)M_PI * q);
                                sk->g180_sink  = 0.55f * b1 + 0.30f * b2 + 0.45f * b3;
                            } else if (sk->g180_kind == 2) {
                                float b = smooth01(p / 0.20f) * (1.0f - smooth01((p - 0.80f) / 0.20f));
                                sk->g180_rot  = smooth01((p - 0.04f) / 0.86f);
                                sk->g180_sink = 0.35f * b;
                                g180_scrape = 1.0f;
                                g180_slow = 3.0f;
                            } else {
                                float press = smooth01(p / 0.18f) * (1.0f - smooth01((p - 0.82f) / 0.18f));
                                bool is_nose = (sk->g180_kind == 1);
                                sk->g180_rot   = smooth01((p - 0.15f) / 0.70f);
                                sk->g180_press = is_nose ? press : -press;
                                sk->g180_pitch = (is_nose ? -17.0f : 15.0f) * ((float)M_PI / 180.0f) * press;
                                sk->g180_sink  = 0.15f * press;
                                g180_scrape = 0.5f;
                                g180_slow = 2.0f;
                                /* Exact browser butter pivot (`slope.ts` L5640-5644): keep pressed ski tips/tails on snow */
                                float reach = is_nose ? (g->rider_kind == HM_RIDER_SKIER ? 0.85f : 1.10f)
                                                      : -(g->rider_kind == HM_RIDER_SKIER ? 0.78f : 1.00f);
                                float ax0 = sinf(sk->facing) * reach, az0 = cosf(sk->facing) * reach;
                                float rot_a = sk->g180_dir * (float)M_PI * sk->g180_rot;
                                float cr = cosf(rot_a), sr = sinf(rot_a);
                                float ax1 = ax0 * cr + az0 * sr, az1 = -ax0 * sr + az0 * cr;
                                float fade = 1.0f - smooth01((p - 0.65f) / 0.35f);
                                sk->g180_shift_x = (ax0 - ax1) * fade;
                                sk->g180_shift_z = (az0 - az1) * fade;
                                sk->g180_lift    = fabsf(reach) * sinf(fabsf(sk->g180_pitch));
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

                    /* Exact `DEEP` powder off-piste + `STONES` rocky grit (`slope.ts` L2431-2472) */
                    float out_edge = fmaxf(fmaxf(lo - sk->left_off, sk->left_off - hi), -4.0f - sk->down_s);
                    float bare = (out_edge > 0.5f && sk->ground_n.y < 0.72f) ? smooth01((0.72f - sk->ground_n.y) / 0.16f) : 0.0f;
                    sk->stones += (bare - sk->stones) * ease_rate(sdt, 12.0f);
                    float want_deep = g->demo_mode ? 0.0f : smooth01((out_edge + 1.0f) / 6.0f) * (1.0f - bare);
                    sk->deep += (want_deep - sk->deep) * ease_rate(sdt, want_deep < sk->deep ? 25.0f : 4.0f);
                    sk->powder = sk->deep * smooth01((0.5f - bare) / 0.5f);
                    float sink_max = (g->rider_kind == HM_RIDER_SKIER) ? 0.17f : 0.22f;
                    sk->sunk = sk->powder * sink_max * (1.0f - 0.5f * smooth01((sk->speed - 8.0f) / 12.0f));

                    /* Exact browser `SHOVE` (run start) + `SKATE` + `SKATE_BOOST` + uphill climb (`slope.ts` L2380-2422)! */
                    sk->shove_timer = fmaxf(0.0f, sk->shove_timer - sdt);
                    float shove_push = (braking || g->score.run_finished) ? 0.0f : (3.5f * smooth01(sk->shove_timer / 1.6f));
                    const float SK_BELOW = 10.0f / 3.6f, SK_UNTIL = 25.0f / 3.6f;
                    const float SK_PUSH = 3.6f, SK_RATE = 0.75f, SK_STEEP = 0.57f, SK_CLIMB = 2.0f, STRIDE_SHARE = 0.375f;
                    bool can_skate = !braking && !sk->g180_active && !g->score.run_finished;
                    bool boost_skate = can_skate && eff_jump && !sk->plan.active;
                    if (!can_skate || (!boost_skate && sk->speed >= SK_UNTIL)) sk->skating = false;
                    else if (boost_skate || sk->speed < SK_BELOW) sk->skating = true;
                    sk->skate += ((sk->skating ? 1.0f : 0.0f) - sk->skate) * ease_rate(sdt, 4.0f);
                    float quick_s = 1.0f + 0.6f * smooth01((sk->speed - SK_BELOW) / (8.0f * 1.2f));
                    if (sk->skate > 0.005f) sk->stride = fmodf(sk->stride + sdt * SK_RATE * quick_s, 1.0f);
                    float skate_push = 0.0f;
                    if (sk->skating) {
                        float q = fmodf(sk->stride, 0.5f) / 0.5f;
                        float swell = sinf((float)M_PI * fminf(1.0f, q / 0.75f));
                        swell *= swell;
                        float against = G * rise * level + 0.12f * sk->deep * into;
                        float uphill = fminf(fmaxf(0.0f, against), G * SK_STEEP) * (1.0f - smooth01((sk->speed - SK_CLIMB) / 1.5f));
                        float fading = 1.0f - smooth01((sk->speed - 8.0f) / 16.0f);
                        skate_push = (SK_PUSH * fading + uphill / STRIDE_SHARE) * swell;
                    }

                    /* Exact `drag` & `pull` from `slope.ts` L5528 & L5544! */
                    float top_mult = g->combat.speed_mult;
                    float drag = (0.0065f + (0.0037f - 0.0065f) * sk->tuck_amt + (0.012f - 0.0065f) * sk->tall_amt)
                               / (top_mult * top_mult);
                    float pull = shove_push + skate_push
                               - ((g->demo_mode || sk->plan.active) ? 0.0f : 2.5f * sk->slip) /* (edges washed out past their hold) */
                               - G * rise * level
                               - (0.04f + 0.5f * sk->stones * smooth01(sk->speed / 6.0f) + 0.12f * sk->deep) * into
                               - (drag + 0.005f * sk->deep) * sk->speed * sk->speed
                               - 0.05f * fabsf(turning) * sk->speed
                               - 7.0f * sk->brake_amt
                               - (g->camp_stopping ? 6.0f * sk->brake_amt : 0.0f)
                               - 6.0f * fabsf(sinf(pivot))
                               - g180_slow * g180_side_on;
                    sk->speed = fmaxf(0.0f, sk->speed + pull * sdt);
                    sk->vx = go.x * sk->speed * level;
                    sk->vz = go.z * sk->speed * level;
                    sk->x += sk->vx * sdt;
                    sk->z += sk->vz * sdt;
                    sk->x = hm_clampf(sk->x, g->cdlod.world_x0 + 64.0f, g->cdlod.world_x1 - 64.0f);
                    sk->z = hm_clampf(sk->z, g->cdlod.world_z0 + 64.0f, g->cdlod.world_z1 - 64.0f);

                    /* Obstacle collisions (trees, boulders, houses) */
                    float body_r = (g->rider_kind == HM_RIDER_SKIER) ? 0.35f : 0.60f;
                    float went_x = sk->x, went_z = sk->z;
                    if (!g->demo_mode) sk->speed *= hm_give_brushed(&g->giving, sk->x, sk->y, sk->z, body_r, sk->speed * sdt);
                    if (resolve_tree(g, hm_world_collide_tree(&g->world, sk->x, sk->z, body_r), go, sdt) ||
                        resolve_obstacle(g, hm_world_collide_boulder(&g->world, sk->x, sk->z, sk->y, body_r), go) ||
                        resolve_obstacle(g, hm_world_collide_house(&g->world, sk->x, sk->z, sk->y, body_r, false), go)) {
                        goto post_physics;
                    }
                    /* (Put out of a tree or a wall, up the hill or down it: no rise it has skied, or it was thrown into the air by it.) */
                    if (sk->x != went_x || sk->z != went_z) sk->y += ground_with_kickers(g, sk->x, sk->z) - ground_with_kickers(g, went_x, went_z);

                    /* Exact Ballistic Takeoff Check (`slope.ts` L5323-5358) at 120 Hz! */
                    float g1 = ground_with_kickers(g, sk->x, sk->z);
                    float thrown = sk->y + sk->vy * sdt - 0.5f * G * sdt * sdt;
                    float bump_share_now = 0.0f;
                    float bump_now = hm_world_kicker_lift(&g->world, sk->x, sk->z, &bump_share_now);
                    float nose = atanf((bump_now - hm_world_kicker_lift(&g->world, sk->x - go.x * 0.3f, sk->z - go.z * 0.3f, NULL)) / 0.3f);

                    if (g1 < thrown - 0.03f) {
                        sk->y = thrown;
                        skier_take_off(g, hm_v3(sk->vx, sk->vy - G * sdt, sk->vz), nose, sk->pop, false, eff_barrel);
                    } else {
                        sk->vy = hm_clampf((g1 - sk->y) / sdt, -sk->speed, sk->speed);
                        /* Off a kicker, rising no faster than the snow has over the last fifth of a second: an edge a hand high is taken up by
                           the knees, not skied as a wall straight up (`stepRide`). */
                        if (sk->vy > 0.0f && bump_now < 0.01f) {
                            float back = fmaxf(1.0f, sk->speed * 0.2f);
                            float had = (g1 - ground_with_kickers(g, sk->x - go.x * back, sk->z - go.z * back)) / back * sk->speed * level;
                            sk->vy = fminf(sk->vy, fmaxf(0.0f, had));
                        }
                        sk->y = g1;
                        sk->out_bump = bump_now;

                        /* Exact `KNOLL` natural crest airtime (`slope.ts` L5342-5358) */
                        if (!sk->g180_active && bump_now < 0.01f && sk->speed > 19.0f && g->time_sec > sk->knoll_after) {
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
                                skier_take_off(g, hm_v3(sk->vx, sk->vy + spring, sk->vz), nose, 0.0f, true, false);
                            }
                        }
                    }

                    /* Surface normal (`e = 0.5m`), exact browser `lean`, `flickL/R`, `facing`/`chestTo`, `flex`, `back`, `pop` (`slope.ts` L5596-5646) */
                    hm_vec3 raw_n = hm_v3_norm(hm_v3(-gx, 1.0f, -gz));
                    float ne = ease_rate(sdt, 14.0f);
                    sk->ground_n = hm_v3_norm(hm_v3(
                        hm_lerpf(sk->ground_n.x, raw_n.x, ne),
                        hm_lerpf(sk->ground_n.y, raw_n.y, ne),
                        hm_lerpf(sk->ground_n.z, raw_n.z, ne)
                    ));
                    float lean_target = hm_clampf(atanf((sk->speed * turning) / G) / (48.0f * (float)M_PI / 180.0f), -1.5f, 1.5f)
                                      * (1.0f - sk->brake_amt) * (1.0f - 0.4f * sk->skid);
                    float leant = sk->lean_angle;
                    sk->lean_angle += (lean_target - sk->lean_angle) * ease_rate(sdt, 10.0f);
                    /* What the turn weighs on its legs: pressed down by a carve at speed, light as it goes over from one edge to the other */
                    float light = smooth01((fabsf(sk->lean_angle - leant) / fmaxf(sdt, 1e-4f) - 0.8f) / 2.4f) * (1.0f - smooth01(fabsf(sk->lean_angle) / 0.55f));
                    float want_load = smooth01(((sk->speed * fabsf(turning)) / G - 0.5f) / 1.7f) * (1.0f - sk->brake_amt) - 1.2f * light;
                    sk->load += (hm_clampf(want_load, -1.0f, 1.0f) - sk->load) * ease_rate(sdt, 9.0f);

                    /* Inside pole flick / horse nod on turn initiation (`FLICK = 0.3`) */
                    float turn_side = (fabsf(sk->lean_angle) > 0.2f) ? (sk->lean_angle > 0.0f ? 1.0f : -1.0f) : 0.0f;
                    if (turn_side != 0.0f && turn_side != sk->lean_side) {
                        if (turn_side > 0.0f) sk->flick_l = 0.3f; else sk->flick_r = 0.3f;
                    }
                    if (turn_side != 0.0f) sk->lean_side = turn_side;
                    sk->flick_l = fmaxf(0.0f, sk->flick_l - sdt);
                    sk->flick_r = fmaxf(0.0f, sk->flick_r - sdt);

                    /* Body facing (`ride.facing` + `chestTo`): human chest stays turned downhill (0.5), horse follows skis (0.95)! */
                    float run_yaw = atan2f(run_t.x, run_t.y);
                    float way_rel = wrap_angle(sk->heading - run_yaw);
                    float facing_f = (g->rider_kind == HM_RIDER_SKIER) ? 0.5f : 0.95f;
                    float switch_yaw = sk->riding_switch ? (float)M_PI : 0.0f;
                    float want_facing = wrap_angle(run_yaw + chest_to(way_rel, facing_f) + switch_yaw);
                    sk->facing = wrap_angle(sk->facing + wrap_angle(want_facing - sk->facing) * ease_rate(sdt, 2.0f));

                    /* Terrain undulation knee flex + high-speed chatter + stone jarring (`slope.ts` L5619-5624) */
                    float g0_here = ground_with_kickers(g, sk->x, sk->z);
                    float bend = ground_with_kickers(g, sk->x + go.x, sk->z + go.z) - 2.0f * g0_here
                               + ground_with_kickers(g, sk->x - go.x, sk->z - go.z);
                    float chatter = 0.05f * smooth01((sk->speed - 12.0f) / 10.0f)
                                  * sinf(g->time_sec * 47.0f) * sinf(g->time_sec * 13.3f);
                    float jar = 0.9f * sk->stones * smooth01(sk->speed / 8.0f)
                              * sinf(g->time_sec * 19.0f) * sinf(g->time_sec * 7.3f + 1.0f);
                    float want_flex = hm_clampf((bend * sk->speed * sk->speed) / 14.0f, -1.0f, 1.0f) + chatter + jar;
                    sk->flex += (want_flex - sk->flex) * ease_rate(sdt, 9.0f);
                    sk->back_blend += ((sk->riding_switch ? 1.0f : 0.0f) - sk->back_blend) * ease_rate(sdt, 3.0f);

                    sk->pop = (sk->out_bump > 0.02f && nose > 0.02f) ? smooth01((bump_share_now - 0.45f) / 0.45f) : 0.0f;
                    sk->sink = fmaxf(0.0f, sk->sink - sdt * 1.5f);
                    float ramp_crouch = (sk->out_bump > 0.05f) ? (0.5f * hm_clampf(sinf(nose) / 0.34f, 0.0f, 1.0f) * (1.0f - sk->pop)) : 0.0f;
                    float want_abs = fmaxf(fmaxf(ramp_crouch, sk->sink), sk->g180_sink);
                    /* On a spring: down hard, up past where it stood and settled (`stepRide` in `game/slope.ts`) */
                    float spring_dt = fminf(sdt, 0.05f);
                    sk->sinking += ((want_abs - sk->absorb) * 300.0f - sk->sinking * 20.0f) * spring_dt;
                    sk->absorb = hm_clampf(sk->absorb + sk->sinking * spring_dt, -0.25f, 1.15f);
                    float wound = (sk->out_bump > 0.05f && nose > 0.02f && fabsf(sk->ask_x) > 0.3f)
                                ? -copysignf(smooth01((fabsf(sk->ask_x) - 0.3f) / 0.4f), sk->ask_x) * (1.0f - sk->pop) * (sk->riding_switch ? -1.0f : 1.0f) : 0.0f;
                    sk->wind += (wound - sk->wind) * ease_rate(sdt, 12.0f);

                    /* Smoothly settle any residual landing spin/flip over 0.25s (`ride.settle` in `slope.ts` L5614-5629)! */
                    float settling = smooth01(sk->settle_left / fmaxf(sk->settle_long, 0.25f));
                    sk->save_pose = saving * smooth01((sk->save_long - sk->save_left) / 0.1f);
                    sk->save_left = fmaxf(0.0f, sk->save_left - sdt);
                    sk->settle_left = fmaxf(0.0f, sk->settle_left - sdt);

                    float brake_pivot = sk->brake_side * (78.0f * (float)M_PI / 180.0f) * sk->brake_amt;
                    float ski_world = sk->heading + pivot + brake_pivot;
                    float g180_yaw = sk->g180_active ? (sk->g180_dir * (float)M_PI * sk->g180_rot) : 0.0f;
                    float horse_pow_pitch = (g->rider_kind == HM_RIDER_SKIER) ? 0.0f : ((7.0f * (float)M_PI / 180.0f) * sk->powder);
                    sk->ski_yaw   = sk->facing;
                    sk->ski_rel   = wrap_angle(ski_world + switch_yaw - sk->facing);
                    sk->vis_spin  = sk->settle_spin * settling + g180_yaw;
                    sk->vis_flip  = sk->settle_flip * settling;
                    sk->vis_roll  = 0.0f;
                    sk->vis_pitch = sk->g180_pitch + horse_pow_pitch;
                    sk->vis_cork  = 0.0f;
                    (void)g180_scrape;
                }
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

    /* Interactive Village Stations, Walkable Interiors, NPCs & Seamless Cave Camp Entry (`stepCamp` in `slope.ts` L8888-8927) */
    hm_vec3 ppos = hm_v3(sk->x, sk->y, sk->z);
    hm_village_update(&g->village, &g->world, &g->slice, ppos, &g->score, &g->combat, sim_dt, g->time_sec);
    if (!sk->fallen && !g->demo_mode) {
        /* Automatic smooth camp braking when skiing into a cave camp clearing, and auto skis-on when walking back out! */
        if (g->camp_left_run == g->active_run && !hm_dungeon_in_camp(&g->dungeon, g->active_run, ppos, 18.0f)) {
            g->camp_left_run = -1;
        }
        if (!sk->on_foot && !sk->airborne && g->ret.mode == HM_RET_NONE && g->camp_left_run != g->active_run) {
            bool in_c = hm_dungeon_in_camp(&g->dungeon, g->active_run, ppos, 0.5f);
            if (in_c) {
                if (!g->camp_stopping) {
                    g->camp_stopping = true;
                    hm_score_banner(&g->score, "The camp", "skis off here, and on foot into the cave", 2.4f);
                }
                if (sk->speed < 1.8f) {
                    g->camp_stopping = false;
                    sk->on_foot = true;
                    sk->speed = 0.0f;
                    hm_score_banner(&g->score, "Skis off at the camp", "WASD to walk into the cave mouth · walk out of camp for skis on", 3.5f);
                }
            } else {
                g->camp_stopping = false;
            }
        } else if (sk->on_foot && !g->village.prompt[0]) {
            if (hm_dungeon_near_mouth(&g->dungeon, g->active_run, ppos)) {
                /* Walking straight into the arched cave mouth enters the dungeon seamlessly! */
                hm_vec3 mp = g->dungeon.mouth_pos[g->active_run];
                float md = hypotf(sk->x - mp.x, sk->z - mp.z);
                if (md < 2.8f || in->interact) {
                    hm_game_enter_cave(g);
                } else {
                    snprintf(g->context_prompt, sizeof(g->context_prompt),
                             "Walk into the cave mouth or press [E] to enter the Dungeon ([Shift+Y] Deeps)");
                }
            } else if (hm_dungeon_in_camp(&g->dungeon, g->active_run, ppos, 1.5f)) {
                snprintf(g->context_prompt, sizeof(g->context_prompt),
                         "Cave Camp — Walk into the arched cave mouth, or walk back onto the piste for skis on");
            } else if (!g->village.in_interior && hm_dungeon_in_camp(&g->dungeon, g->active_run, ppos, 16.0f)) {
                /* Walked back out of the cave camp -> skis back on automatically (`skisOn`)! */
                sk->on_foot = false;
                sk->speed = 4.0f;
                g->camp_left_run = g->active_run;
                hm_score_banner(&g->score, "Skis on", "and away!", 1.8f);
            }
        }

        if (g->village.prompt[0]) {
            snprintf(g->context_prompt, sizeof(g->context_prompt), "%s", g->village.prompt);
            if (in->interact) {
                bool lift = false, king = false, crypt = false, toggle_skis = false;
                if (hm_village_interact(&g->village, &g->score, &g->combat, &lift, &king, &crypt, &toggle_skis)) {
                    g->sfx.loot = true;
                    if (king) g->king_due = true;
                    if (toggle_skis) sk->on_foot = !sk->on_foot;
                    if (crypt) {
                        hm_dungeon_enter(&g->dungeon, g->active_run, &g->score, g->daily_dungeon, true, false);
                        snap_dungeon_camera(g);
                    }
                    else if (lift) hm_game_reset_run(g, g->active_run + 1);
                }
            }
        } else if (!sk->on_foot && hm_dungeon_near_mouth(&g->dungeon, g->active_run, ppos)) {
            snprintf(g->context_prompt, sizeof(g->context_prompt),
                     "[E] Enter Mountain Cave Dungeon (or stop in the campfire clearing)");
            if (in->interact) hm_game_enter_cave(g);
        }
    }

    /* Score, Active-Run Slalom Gates & Medals (aerial trick scoring is handled directly in `land_()`!) */
    bool bad_landing = false, toggle_switch = false, trick_chime_unused = false;
    hm_score_step(&g->score, &g->slice, &g->world, g->active_run,
                  ppos, sk->heading, sk->speed, prev_down_s, sk->down_s, sk->left_off,
                  sk->airborne, false,
                  eff_left, eff_right, eff_fwd, eff_brake, eff_grab, eff_barrel,
                  sim_dt, &g->sfx.gate_chime, &trick_chime_unused, &bad_landing, &toggle_switch);
    (void)landed_this_frame;
    (void)trick_chime_unused;

    /* Switch toggle & crash checks on landing are handled continuously inside `land_()` (`stepAir`). */
    (void)toggle_switch;
    (void)bad_landing;
    (void)landing_blow;

    /* Orc Hunt Combat (6 Foes + d20 Rolls + 7-Tier `slopeArms.ts` Ladder + Loot Pack) */
    hm_combat_step(&g->combat, &g->slice, &g->score, &g->spectacle, ppos, sk->heading, sk->speed,
                   eff_fire, sim_dt, &g->sfx.shot, &g->sfx.boom, &g->sfx.hit, &g->sfx.loot);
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

    /* Evaluate 32-Bone GPU Skinning Palette with exact browser `RideControls` & `AirControls` (`alpine.ts` & `horse.ts`)! */
    {
        hm_anim_pose_in ap;
        memset(&ap, 0, sizeof(ap));
        ap.mounted       = (g->rider_kind == HM_RIDER_MOUNTED);
        ap.on_foot       = sk->on_foot;
        ap.airborne      = sk->airborne;
        ap.armed         = g->combat.enabled && g->rider_kind != HM_RIDER_HORSE;
        ap.weapon_kind   = (int)g->combat.weapon;
        ap.aim_yaw_local = g->combat.aim_yaw_local;
        ap.aim_pitch     = g->combat.aim_pitch;
        ap.swing_active  = g->combat.swing_active;
        ap.swing_phase   = g->combat.swing_phase;
        ap.swing_side    = g->combat.swing_side;
        ap.recoil_kick   = g->combat.recoil_kick;
        ap.riding_switch = sk->riding_switch;
        ap.grab          = (hm_grab_style)g->score.grab_kind;

        float mirror = sk->riding_switch ? -1.0f : 1.0f;
        float bump_l = (sk->flick_l > 0.0f ? sinf((float)M_PI * (0.3f - sk->flick_l) / 0.3f) : 0.0f) * (1.0f - sk->tuck_amt);
        float bump_r = (sk->flick_r > 0.0f ? sinf((float)M_PI * (0.3f - sk->flick_r) / 0.3f) : 0.0f) * (1.0f - sk->tuck_amt);

        ap.speed     = sk->speed;
        ap.lean_s    = sk->lean_angle * mirror;
        ap.ski_rel   = sk->ski_rel;
        ap.tuck      = sk->tuck_amt;
        ap.tall      = sk->tall_amt;
        ap.brake     = sk->brake_amt;
        ap.skid      = fmaxf(sk->skid, 0.7f * sk->slip);
        ap.absorb    = sk->absorb;
        ap.flick_l   = sk->riding_switch ? bump_r : bump_l;
        ap.flick_r   = sk->riding_switch ? bump_l : bump_r;
        ap.pop       = sk->pop;
        ap.wind      = sk->wind;
        ap.flex      = sk->flex;
        ap.back      = sk->back_blend;
        ap.press     = sk->g180_press;
        ap.skate     = sk->skate;
        ap.stride    = sk->stride;
        ap.powder    = sk->powder;
        ap.foot_turn = sk->foot_turn;
        ap.load      = sk->load;
        if (sk->save_left > 0.0f && !sk->airborne) {
            float t = sk->save_long - sk->save_left;
            ap.save = sk->save_pose;
            ap.sway = sk->save_side * mirror * cosf(t / fmaxf(sk->save_long, 0.1f) * 6.2831853f * 1.1f);
            ap.sat  = sk->save_sat * mirror * (1.0f - smooth01(t / (0.7f * fmaxf(sk->save_long, 0.1f))));
        }

        if (sk->airborne) {
            float flipped = (fabsf(sk->air_flip_to) > 1e-4f) ? (g->score.flip_rad / sk->air_flip_to) : 0.0f;
            ap.air_tuck   = fmaxf(0.0f, fmaxf(sk->ask_y, sk->air_roll_tuck));
            ap.air_flight = (sk->air_kind == HM_AIR_FLIGHT) ? smooth01(sk->air_time / 0.3f) : sk->air_flown;
            ap.air_open   = sk->air_open;
            ap.air_throw  = (sk->air_kind == HM_AIR_FLIP && !sk->air_front) ? ((1.0f - smooth01(sk->air_time / 0.35f)) * (1.0f - sk->air_style[3])) : 0.0f;
            ap.air_wrap   = (fabsf(sk->air_spin_to) > 1e-4f) ? smooth01(sk->air_time / 0.2f) : 0.0f;
            ap.air_pop    = sk->air_pop0 * (1.0f - smooth01(sk->air_time / 0.26f));
            ap.air_set    = sk->air_set;
            ap.air_lead   = (sk->air_spin_to - g->score.spin_rad) * smooth01(sk->air_time / 0.15f);
            ap.air_spot   = sk->air_front ? 0.0f : smooth01((flipped - 0.45f) / 0.3f);
            ap.air_ball   = (sk->air_kind == HM_AIR_FLIP) ? smooth01((flipped - 0.08f) / 0.2f) * (1.0f - smooth01((flipped - 0.7f) / 0.2f))
                          * (1.0f - fmaxf(sk->air_style[3], fmaxf(sk->air_style[0], sk->air_style[1]))) * (sk->air_spin_dir != 0.0f ? 0.55f : 1.0f) : 0.0f;
            float thrown  = sk->air_time - sk->air_front_at;
            ap.air_dive   = sk->air_front ? smooth01(thrown / 0.08f) * (1.0f - smooth01((thrown - 0.1f) / 0.35f)) * (1.0f - sk->air_style[3]) : 0.0f;
            ap.air_daffy  = sk->air_style[4];
            ap.air_truck  = sk->air_style[5];
            ap.air_tweak  = smooth01((fmaxf(sk->air_held[0], sk->air_held[1]) - 0.15f) / 0.7f);
            ap.air_layout = sk->air_style[3];
            ap.air_spread = sk->air_style[2];
            ap.air_mute   = sk->air_style[0];
            ap.air_tail   = sk->air_style[1];
            ap.air_reach  = (sk->air_kind == HM_AIR_HOP) ? 0.0f : (1.0f - smooth01(sk->air_left / 0.2f));
            ap.air_cross  = (fabsf(sk->air_flip_to) > 1e-4f && fabsf(sk->air_spin_dir) > 0.1f) ? smooth01((sk->air_time - 0.15f) / 0.25f) : 0.0f;
        }
        ap.time_sec = g->time_sec;
        ap.dt       = sim_dt;
        hm_anim_eval(&g->anim, &ap);
    }

    /* ==================== EXACT BROWSER CAMERA SYSTEM (`placeView`, `placeCinema`, `placeIsoView` in `slope.ts` L10294-10760) ==================== */
    if (g->sfx.hit) g->blade_jolt = fmaxf(g->blade_jolt, 0.75f);
    g->blade_jolt *= expf(-14.0f * dt);

    g->cam_roll = 0.0f;
    if (g->cam_mode == HM_CAM_FREE) {
        if (in->mouse_look) {
            g->cam_yaw   -= in->mouse_dx * 0.0045f;
            g->cam_pitch  = hm_clampf(g->cam_pitch - in->mouse_dy * 0.0045f, -1.45f, 1.45f);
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
        g->cam_placed = false;
    } else if (sk->on_foot) {
        /* Exact browser `placeIsoView` (`slope.ts` L10294-10323):
         *   ISO = { pitch: 56°, far: 18, fov: 38°, swing: 0.9s, town: { pitch: 34°, far: 1.0 } } */
        bool in_town = !g->village.in_interior && !hm_dungeon_in_camp(&g->dungeon, g->active_run, ppos, 18.0f);
        float pitch = (in_town ? 34.0f : 56.0f) * ((float)M_PI / 180.0f);
        float dist  = (g->village.in_interior ? 12.0f : 18.0f) * hm_clampf(g->cam_dist_mult, 0.5f, 3.0f);
        float iy = 0.78539816f;
        if (hm_dungeon_in_camp(&g->dungeon, g->active_run, ppos, 18.0f)) {
            iy = g->dungeon.mouth_yaw[g->active_run] + (float)M_PI + 0.78539816f;
        }
        hm_vec3 tgt = hm_v3(sk->x, sk->y + 1.0f, sk->z);
        if (!g->cam_was_foot) {
            g->cam_was_foot = true;
            g->cam_swing_from = g->cam_pos;
            g->cam_swing_tgt_from = g->cam_target;
            g->cam_swing_t = 0.0f;
            g->cam_follow = tgt;
        }
        g->cam_swing_t += dt;
        float kf = ease_rate(dt, 9.0f);
        g->cam_follow = hm_v3_add(g->cam_follow, hm_v3_scale(hm_v3_sub(tgt, g->cam_follow), kf));
        hm_vec3 eye = hm_v3(
            g->cam_follow.x - sinf(iy) * dist * cosf(pitch),
            g->cam_follow.y + dist * sinf(pitch),
            g->cam_follow.z - cosf(iy) * dist * cosf(pitch)
        );
        float gc = hm_slice_height(&g->slice, eye.x, eye.z) + 1.4f;
        if (eye.y < gc) eye.y = gc;
        float k_sw = smooth01(g->cam_swing_t / 0.9f);
        if (k_sw < 1.0f) {
            g->cam_pos = hm_v3(hm_lerpf(g->cam_swing_from.x, eye.x, k_sw),
                               hm_lerpf(g->cam_swing_from.y, eye.y, k_sw),
                               hm_lerpf(g->cam_swing_from.z, eye.z, k_sw));
            g->cam_target = hm_v3(hm_lerpf(g->cam_swing_tgt_from.x, g->cam_follow.x, k_sw),
                                  hm_lerpf(g->cam_swing_tgt_from.y, g->cam_follow.y, k_sw),
                                  hm_lerpf(g->cam_swing_tgt_from.z, g->cam_follow.z, k_sw));
        } else {
            g->cam_pos = eye;
            g->cam_target = g->cam_follow;
        }
        g->cam_yaw  = iy;
        g->fovy_deg = hm_lerpf(g->fovy_deg, 38.0f, ease_rate(dt, 4.5f));
        g->cam_placed = false;
    } else {
        /* Exact browser `placeView` + `placeCinema` (`slope.ts` L10601-10755)! */
        g->cam_was_foot = false;
        const hm_run *r = &g->slice.runs[g->active_run];
        hm_vec2 run_dir2 = { sinf(sk->heading), cosf(sk->heading) };
        float dummy_s = sk->down_s, dummy_l = 0.0f;
        hm_run_frame(r, sk->x, sk->z, sk->down_s, &dummy_s, &dummy_l, &run_dir2);
        hm_vec3 down  = hm_v3_norm(hm_v3(run_dir2.x, 0.0f, run_dir2.y));
        hm_vec3 aside = hm_v3(down.z, 0.0f, -down.x);
        hm_vec3 sdir  = hm_v3(sinf(sk->heading), 0.0f, cosf(sk->heading));
        hm_vec3 at    = hm_v3(sk->x, sk->y, sk->z);

        /* Exact longitudinal lock + lateral-only easing (`slope.ts` L10685-10690): ZERO high-speed rubber-band lag! */
        if (!g->cam_placed) {
            g->cam_follow = at;
            g->cam_ahead  = hm_v3_norm(hm_v3_add(hm_v3_scale(down, 0.35f), hm_v3_scale(sdir, 0.65f)));
            g->cam_travel = sdir;
            g->cam_iso_turn = hm_v3_norm(hm_v3_add(hm_v3_scale(down, 0.70710678f), hm_v3_scale(aside, 0.70710678f)));
        } else {
            float dx = at.x - g->cam_follow.x, dz = at.z - g->cam_follow.z;
            float on  = dx * down.x + dz * down.z;
            float off = (dx * aside.x + dz * aside.z) * ease_rate(dt, 3.0f);
            g->cam_follow.x += down.x * on + aside.x * off;
            g->cam_follow.z += down.z * on + aside.z * off;
            g->cam_follow.y  = at.y;
            hm_vec3 want_ahead = hm_v3_norm(hm_v3_add(hm_v3_scale(down, 0.35f), hm_v3_scale(sdir, 0.65f)));
            g->cam_ahead  = hm_v3_norm(hm_v3_add(g->cam_ahead,  hm_v3_scale(hm_v3_sub(want_ahead, g->cam_ahead),  ease_rate(dt, 2.0f))));
            g->cam_travel = hm_v3_norm(hm_v3_add(g->cam_travel, hm_v3_scale(hm_v3_sub(sdir,       g->cam_travel), ease_rate(dt, 1.5f))));
        }

        float d = hm_clampf(g->cam_dist_mult, 0.5f, 3.0f);

        if (g->cam_mode == HM_CAM_CINEMA) {
            /* The browser's `placeCinema` and `rideShots` (`game/slope.ts`), by its director above. */
            static const int STEERED[5] = { SHOT_CHASE, SHOT_LOW, SHOT_CRANE, SHOT_CHASE, SHOT_TOP };
            static const int LOOKS[6] = { SHOT_DOLLY, SHOT_LEAD, SHOT_ARC, SHOT_PASS, SHOT_TELE, SHOT_WIDE };
            static const int JUMPS[4] = { SHOT_SIDE, SHOT_ORBIT, SHOT_LANDING, SHOT_SIDE };
            static const int SMALL[2] = { SHOT_WIDE, SHOT_TOP }, WHOLE[4] = { SHOT_ARC, SHOT_CRANE, SHOT_CHASE, SHOT_TELE }, CLOSE[4] = { SHOT_LOW, SHOT_DOLLY, SHOT_LEAD, SHOT_PASS };
            hm_vec3 see = hm_v3(at.x, at.y + 0.9f, at.z);
            float r0 = cam_rng_01((uint32_t)g->cinema_shot_seq * 7919u + 3u);
            bool first = !g->cam_placed;
            if (!sk->airborne) g->cinema_air_shot_set = false;
            if (g->cam_placed && !sk->airborne && g->cinema_shot_kind != SHOT_CHASE) {
                /* Its skier lost to it behind the land or the trees, or gone far from where it was set down: cut from. */
                hm_vec3 near_trees[48];
                int n = hm_world_trees_about(&g->world, (g->cam_pos.x + at.x) * 0.5f, (g->cam_pos.z + at.z) * 0.5f, 24.0f, near_trees, 48);
                bool lost = cine_hidden(g, g->cam_pos, see, near_trees, n) > 0.8f || (shot_stands(g->cinema_shot_kind) && hm_v3_len(hm_v3_sub(g->cam_pos, at)) > 130.0f);
                g->cinema_lost = lost ? g->cinema_lost + dt : 0.0f;
            }
            if (sk->airborne && sk->air_kind != HM_AIR_HOP && sk->air_T > 0.6f && !g->cinema_air_shot_set) {
                g->cinema_air_shot_set = true;
                cine_choose(g, JUMPS, 4, sk->air_T + 0.9f, sk->air_T, 5, first);
            } else if (first || (g->time_sec > g->cinema_shot_t1 && !sk->airborne) || g->time_sec < g->cinema_shot_t0 || g->cinema_lost > 0.35f) {
                if (g->demo_mode) {
                    /* Sizes in turn, as a film goes from the place to the one in it and back. */
                    static const int SIZES[8] = { 0, 1, 2, 1, 2, 0, 2, 1 };
                    int size = SIZES[g->cinema_shot_seq & 7];
                    if (size == 0) cine_choose(g, SMALL, 2, 4.2f + 1.8f * r0, 0.0f, 6, first);
                    else if (size == 1) cine_choose(g, WHOLE, 4, 3.4f + 1.8f * r0, 0.0f, 6, first);
                    else cine_choose(g, CLOSE, 4, 2.4f + 1.4f * r0, 0.0f, 6, first);
                } else {
                    /* Riding: one to steer by, and between two of those a short look from elsewhere, if the way ahead is open. */
                    cine_subject on = cine_ahead(g, 1.5f);
                    hm_vec3 one[1];
                    bool open = (g->cinema_shot_seq & 1) && sk->speed > 7.0f && !sk->airborne && hm_world_trees_about(&g->world, on.p.x, on.p.z, 4.0f + 1.5f * sk->speed, one, 1) == 0;
                    if (open) cine_choose(g, LOOKS, 6, 2.0f + 0.7f * r0, 0.0f, 6, first);
                    else cine_choose(g, STEERED, 5, 3.6f + 2.0f * r0, 0.0f, 4, first);
                }
            }
            cine_shot shot = { g->cinema_shot_kind, g->cinema_shot_t0, g->cinema_shot_t1, g->cinema_shot_side, g->cinema_shot_a, g->cinema_shot_b, g->cinema_shot_eye };
            cine_subject s = { at, g->cam_travel, sk->speed };
            cine_frame f = cine_view(g, &shot, g->time_sec, &s, aspect);
            bool still = shot_stands(shot.kind);
            float ke = g->cam_placed && !still ? ease_rate(dt, 4.0f) : 1.0f, kl = g->cam_placed ? ease_rate(dt, still ? 9.0f : 6.0f) : 1.0f;
            g->cam_eye_off = hm_v3_add(g->cam_eye_off, hm_v3_scale(hm_v3_sub(hm_v3_sub(f.eye, at), g->cam_eye_off), ke));
            g->cam_pos = hm_v3_add(at, g->cam_eye_off);
            float min_y = ground_with_kickers(g, g->cam_pos.x, g->cam_pos.z) + 0.35f;
            if (g->cam_pos.y < min_y) g->cam_pos.y = min_y;
            g->cam_look_off = hm_v3_add(g->cam_look_off, hm_v3_scale(hm_v3_sub(hm_v3_sub(f.look, at), g->cam_look_off), kl));
            g->cam_target = hm_v3_add(at, g->cam_look_off);
            g->fovy_deg = g->cam_placed ? hm_lerpf(g->fovy_deg, f.fov, ease_rate(dt, 4.0f)) : f.fov;
            g->cam_roll = f.roll;
            hm_vec3 to_tgt = hm_v3_sub(g->cam_target, g->cam_pos);
            g->cam_yaw = atan2f(to_tgt.x, to_tgt.z);
        } else {
            /* Behind, Beside, or Isometric skiing (`slope.ts` L10695-10744) */
            float spd_t = smooth01((sk->speed - 14.0f) / 16.0f);
            float want_fov = (g->cam_mode == HM_CAM_ISO) ? 38.0f
                           : (50.0f + (g->cam_mode == HM_CAM_BEHIND ? 8.0f * spd_t : 0.0f));
            g->fovy_deg = g->cam_placed ? hm_lerpf(g->fovy_deg, want_fov, ease_rate(dt, 1.8f)) : want_fov;

            hm_vec3 want_at = at, aim = at;
            if (g->cam_mode == HM_CAM_BEHIND) {
                want_at = over_snow(g, hm_v3_sub(g->cam_follow, hm_v3_scale(g->cam_ahead, 9.0f * d)), 3.4f * d);
                want_at.y = fmaxf(want_at.y, at.y + 1.6f * d);
                aim = over_snow(g, hm_v3_add(g->cam_follow, hm_v3_scale(g->cam_ahead, 6.0f)), 0.6f);
            } else if (g->cam_mode == HM_CAM_BESIDE) {
                want_at = over_snow(g, hm_v3_add(hm_v3_add(g->cam_follow, hm_v3_scale(aside, 14.0f * d)),
                                                 hm_v3_scale(down, -4.0f * d)), 2.2f * d);
                want_at.y = fmaxf(want_at.y, at.y + 0.8f * d);
                aim = hm_v3_add(hm_v3(at.x, at.y + 0.9f, at.z), hm_v3_scale(g->cam_travel, 4.5f * d));
            } else {
                /* Exact browser Iso skiing (`ISO.pitch = 56°`, `ISO_RIDE.far = 30`, 45°-diagonal `isoWay` eased at 0.7) */
                hm_vec3 iw = hm_v3_norm(hm_v3_add(hm_v3_scale(down, 0.70710678f), hm_v3_scale(aside, 0.70710678f)));
                g->cam_iso_turn = g->cam_placed
                    ? hm_v3_norm(hm_v3_add(g->cam_iso_turn, hm_v3_scale(hm_v3_sub(iw, g->cam_iso_turn), ease_rate(dt, 0.7f))))
                    : iw;
                float D = 30.0f * d;
                float ipitch = 56.0f * ((float)M_PI / 180.0f);
                want_at = hm_v3(
                    at.x - g->cam_iso_turn.x * D * cosf(ipitch),
                    at.y + D * sinf(ipitch),
                    at.z - g->cam_iso_turn.z * D * cosf(ipitch)
                );
                aim = hm_v3_add(at, hm_v3_scale(g->cam_travel, fminf(6.0f, sk->speed * 0.25f) * d));
            }

            /* Ease RELATIVE offsets (`eyeOff`, `lookOff`) so camera NEVER trails behind at 100 km/h! */
            hm_vec3 seen = hm_v3(at.x, eye_height(g, at.y, dt), at.z);
            hm_vec3 want_eo = hm_v3_sub(want_at, seen);
            hm_vec3 want_lo = hm_v3_sub(aim, seen);
            float ke = g->cam_placed ? ease_rate(dt, 5.0f) : 1.0f;
            float kl = g->cam_placed ? ease_rate(dt, 6.0f) : 1.0f;
            g->cam_eye_off  = hm_v3_add(g->cam_eye_off,  hm_v3_scale(hm_v3_sub(want_eo, g->cam_eye_off),  ke));
            g->cam_look_off = hm_v3_add(g->cam_look_off, hm_v3_scale(hm_v3_sub(want_lo, g->cam_look_off), kl));

            /* Never under the snow: lifted clear of it ahead of need, let down slowly, what it looks at with it (`EYE` in `slope.ts`). */
            g->cam_pos = hm_v3_add(seen, g->cam_eye_off);
            float floor_y = ground_with_kickers(g, g->cam_pos.x, g->cam_pos.z), lack = fmaxf(0.0f, floor_y + 0.6f - g->cam_pos.y);
            g->cam_lift += (lack - g->cam_lift) * (g->cam_placed ? ease_rate(dt, lack > g->cam_lift ? 14.0f : 2.5f) : 1.0f);
            g->cam_pos.y = fmaxf(g->cam_pos.y + g->cam_lift, floor_y + 0.3f);
            g->cam_target = hm_v3_add(seen, g->cam_look_off);
            g->cam_target.y += g->cam_lift;

            /* Melee impact camera jolt (`bladeJolt` in `slope.ts` L10738) */
            if (g->blade_jolt > 0.003f) {
                float j = 0.09f * g->blade_jolt;
                g->cam_pos.x += sinf(g->time_sec * 71.0f) * j;
                g->cam_pos.y += sinf(g->time_sec * 89.0f + 1.0f) * j * 0.7f;
                g->cam_pos.z += sinf(g->time_sec * 67.0f + 2.0f) * j;
            }
            hm_vec3 to_tgt = hm_v3_sub(g->cam_target, g->cam_pos);
            g->cam_yaw = atan2f(to_tgt.x, to_tgt.z);
        }

        /* Exact browser `keepInPicture(at)` (`slope.ts` L10637): keep skier inside 65% of frame bounds */
        {
            hm_vec3 fdir = hm_v3_norm(hm_v3_sub(g->cam_target, g->cam_pos));
            hm_vec3 rdir = hm_v3_norm(hm_v3_cross(fdir, hm_v3(0.0f, 1.0f, 0.0f)));
            hm_vec3 udir = hm_v3_cross(rdir, fdir);
            hm_vec3 rel  = hm_v3_sub(hm_v3(at.x, at.y + 0.9f, at.z), g->cam_pos);
            float px = hm_v3_dot(rel, rdir), py = hm_v3_dot(rel, udir), pz = hm_v3_dot(rel, fdir);
            if (pz > 0.5f) {
                float half_v = tanf(g->fovy_deg * (float)M_PI / 360.0f);
                float max_v  = atanf(half_v) * 0.65f;
                float max_h  = atanf(half_v * aspect) * 0.65f;
                float ang_h  = atan2f(px, pz);
                float ang_v  = atan2f(py, hypotf(px, pz));
                float over_h = ang_h - hm_clampf(ang_h, -max_h, max_h);
                float over_v = ang_v - hm_clampf(ang_v, -max_v, max_v);
                if (fabsf(over_h) > 1e-4f || fabsf(over_v) > 1e-4f) {
                    float tdist = fmaxf(1.0f, hm_v3_len(hm_v3_sub(g->cam_target, g->cam_pos)));
                    hm_vec3 adj = hm_v3_norm(hm_v3_add(fdir, hm_v3_add(hm_v3_scale(rdir, tanf(over_h)), hm_v3_scale(udir, tanf(over_v)))));
                    g->cam_target = hm_v3_add(g->cam_pos, hm_v3_scale(adj, tdist));
                }
            }
        }
        if (!g->cam_placed) g->prev_vp_valid = false;
        g->cam_placed = true;
    }

    float cur_fovy = g->fovy_deg * (float)(M_PI / 180.0);
    hm_mat4 proj_unjit = hm_mat4_perspective_metal(cur_fovy, aspect, 0.5f, 9500.0f);
    hm_mat4 proj = proj_unjit;
    apply_taa_jitter(g, &proj, viewport_w, viewport_h);
    hm_vec3 view_up = hm_v3(0.0f, 1.0f, 0.0f);
    if (g->cam_roll != 0.0f) {
        hm_vec3 fwd = hm_v3_sub(g->cam_target, g->cam_pos);
        view_up = hm_v3_add(view_up, hm_v3_scale(hm_v3_norm(hm_v3(fwd.z, 0.0f, -fwd.x)), g->cam_roll));
    }
    hm_mat4 view = hm_mat4_look_at(g->cam_pos, g->cam_target, view_up);
    hm_mat4 cur_unjit = hm_mat4_mul(proj_unjit, view);
    g->prev_unjittered_vp = (g->prev_vp_valid && !g->paused) ? g->unjittered_vp : cur_unjit;
    g->unjittered_vp = cur_unjit;
    g->inv_unjittered_vp = hm_mat4_invert(cur_unjit);
    g->prev_vp_valid = !g->paused;
    g->proj_near = 0.5f;
    g->proj_far  = 11400.0f;
    {
        hm_vec3 subj = (g->cam_mode == HM_CAM_FREE) ? g->cam_target : hm_v3(sk->x, sk->y + 1.0f, sk->z);
        float fd = hm_v3_len(hm_v3_sub(g->cam_pos, subj));
        g->focus_dist = isfinite(fd) ? fmaxf(3.0f, fd) : 10.0f;
        g->blur_shutter = g->paused ? 0.0f : (hm_clampf((1.0f / 60.0f) / fmaxf(dt, 1e-3f), 0.005f, 3.0f) * g->blur_level);
    }
    g->view_proj = hm_mat4_mul(proj, view);
    g->inv_view_proj = hm_mat4_invert(g->view_proj);
    hm_frustum fr = hm_frustum_from_vp(g->view_proj);

    hm_vec3 focus = (g->cam_mode == HM_CAM_FREE)
        ? hm_v3_add(g->cam_pos, hm_v3_scale(hm_v3_norm(hm_v3_sub(g->cam_target, g->cam_pos)), 45.0f))
        : hm_v3(sk->x + sinf(sk->heading) * 28.0f, sk->y, sk->z + cosf(sk->heading) * 28.0f);
    /* Snap focus onto the shadow camera's light-space texel grid (`190 / 2048`) to eliminate shadow-edge shimmer while moving. */
    {
        hm_vec3 ref_up = (fabsf(g->sun_dir.y) > 0.98f) ? hm_v3(0.0f, 0.0f, 1.0f) : hm_v3(0.0f, 1.0f, 0.0f);
        hm_vec3 s_right = hm_v3_norm(hm_v3_cross(ref_up, g->sun_dir));
        hm_vec3 s_up    = hm_v3_norm(hm_v3_cross(g->sun_dir, s_right));
        float texel = 190.0f / 2048.0f;
        float rx = floorf(hm_v3_dot(focus, s_right) / texel + 0.5f) * texel;
        float ry = floorf(hm_v3_dot(focus, s_up) / texel + 0.5f) * texel;
        float rz = hm_v3_dot(focus, g->sun_dir);
        focus = hm_v3_add(hm_v3_add(hm_v3_scale(s_right, rx), hm_v3_scale(s_up, ry)), hm_v3_scale(g->sun_dir, rz));
    }
    hm_vec3 sun_eye = hm_v3_add(focus, hm_v3_scale(g->sun_dir, 180.0f));
    g->shadow_vp = hm_mat4_mul(hm_mat4_ortho_metal(-95.0f, 95.0f, -95.0f, 95.0f, 10.0f, 420.0f),
                               hm_mat4_look_at(sun_eye, focus, hm_v3(0.0f, 1.0f, 0.0f)));

    hm_cdlod_select(&g->cdlod, g->cam_pos, &fr, cur_fovy, viewport_h, g->lod_scale);
    hm_world_cull_trees(&g->world, g->cam_pos, focus, &fr, g->lod_scale);
    /* Peer-to-Peer Riding Together (`hm_peers.c` / `slopePeers.ts`) */
    int pmode = g->score.run_finished ? 2 : (sk->on_foot ? 1 : 0);
    hm_peers_step(&g->peers, ppos, sk->heading, sk->speed, g->active_run, pmode, dt, g->time_sec);

    /* Dynamic powder snow dusting accumulating on horse, rider & skis from powder, skids, crashes, and snowfall. */
    {
        float out_m = hm_slice_outside_pistes(&g->slice, -1, sk->x, sk->z);
        float deep_here = hm_clampf(out_m / 6.0f, 0.0f, 1.0f);
        bool in_indoor = g->village.in_interior || (g->dungeon.mode != HM_CAVE_NONE);
        if (in_indoor) {
            g->snow_dust = fmaxf(0.0f, g->snow_dust - sim_dt * 0.35f);
        } else {
            float gain = 0.0f;
            if (!sk->airborne && !sk->on_foot && sk->speed > 3.5f) {
                gain += (deep_here * 0.14f + sk->skid * 0.24f) * hm_clampf(sk->speed / 16.0f, 0.2f, 1.2f);
            }
            if (sk->fallen) gain += 0.65f;
            if (g->weather == HM_WX_SNOW)     gain += 0.05f;
            if (g->weather == HM_WX_WHITEOUT) gain += 0.14f;
            float shed = (sk->speed > 18.0f && deep_here < 0.25f) ? 0.055f : 0.015f;
            g->snow_dust = hm_clampf(g->snow_dust + (gain - shed) * sim_dt, 0.0f, 1.0f);
        }
    }

    float snow_int = (g->weather == HM_WX_WHITEOUT) ? 1.0f : (g->weather == HM_WX_SNOW ? 0.55f : 0.0f);
    float breath_h   = (g->rider_kind == HM_RIDER_SKIER) ? 1.56f : 1.72f;
    float breath_fwd = (g->rider_kind == HM_RIDER_SKIER) ? 0.26f : 0.88f;
    /* The trees gone through, bent (`stepGiving` in `slope.ts`): not on foot, thrown, or under the mountain. */
    {
        bool there = !sk->on_foot && !sk->fallen && g->dungeon.mode == HM_CAVE_NONE;
        hm_give_tree fresh[HM_GIVING];
        hm_vec3 going;
        g->giving.met_n = there ? hm_world_trees_met(&g->world, sk->x, sk->z, 6.0f, g->giving.met, HM_GIVE_MET) : 0;
        int n = hm_give_step(&g->giving, sim_dt, there, sk->x, sk->y, sk->z, (g->rider_kind == HM_RIDER_SKIER) ? 0.35f : 0.60f, fresh, &going);
        if (hm_v3_len(going) > 2.0f) for (int i = 0; i < n; i++) hm_world_shake_tree(&g->world, &fresh[i], going);
    }
    hm_world_update_fx(&g->world, &g->slice, g->cam_pos, ppos, sk->heading, sk->speed, fmaxf(sk->skid, fmaxf(0.6f * sk->slip, 0.7f * sk->save_pose)),
                       sk->airborne || sk->fallen, sk->on_foot, g->village.in_interior,
                       breath_h, breath_fwd, sk->land_impulse, snow_int, sim_dt, g->time_sec);
}
