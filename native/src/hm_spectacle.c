#include "hm_spectacle.h"

#include <math.h>
#include <string.h>

void hm_spectacle_init(hm_spectacle_sys *sp) {
    memset(sp, 0, sizeof(*sp));
    sp->next_spec_cycle = 0;
}

void hm_spectacle_reset(hm_spectacle_sys *sp) {
    int cyc = sp->next_spec_cycle;
    memset(sp, 0, sizeof(*sp));
    sp->next_spec_cycle = cyc;
}

static void push_prop(hm_spectacle_sys *sp, hm_dyn_prop p) {
    if (sp->dyn_prop_count < HM_MAX_SPEC_PROPS) {
        sp->dyn_props[sp->dyn_prop_count++] = p;
    }
}

void hm_spectacle_lay_arena(hm_spectacle_sys *sp, const hm_slice *slice, int run_idx, float start_s) {
    if (run_idx < 0 || run_idx >= slice->run_count) return;
    const hm_run *r = &slice->runs[run_idx];
    sp->arena_active = true;
    sp->arena_run = run_idx;
    sp->arena_s0 = start_s;
    sp->arena_s1 = start_s + 140.0f;
    sp->booster_count = 0;
    for (int i = 0; i < 4; i++) {
        float s = start_s + 24.0f + (float)i * 30.0f;
        int k = (int)(s / fmaxf(r->step, 1.0f));
        if (k < 2 || k >= r->count - 2) continue;
        hm_vec2 p = r->points[k];
        sp->booster_pos[sp->booster_count++] = hm_v3(p.x, hm_slice_height(slice, p.x, p.y) + 0.15f, p.y);
    }
}

const char *hm_spectacle_trigger_yeti_launch(hm_spectacle_sys *sp, hm_vec3 pos, float yaw) {
    static const hm_spectacle_kind order[6] = {
        HM_SPEC_SAUCER, HM_SPEC_BIPLANE, HM_SPEC_TORNADO, HM_SPEC_ROBOTARM, HM_SPEC_SNOWMAN, HM_SPEC_CART
    };
    static const char *names[6] = {
        "YETI ABDUCTED BY UFO SAUCER!",
        "YETI SNAGGED BY ALPINE BIPLANE!",
        "YETI SWEPT INTO SNOW TORNADO!",
        "YETI FLUNG BY GIANT ROBOT ARM!",
        "GIANT SNOWMAN GUARDIAN AWAKES!",
        "YETI BLASTED OFF ON ROCKET CART!"
    };
    int idx = (sp->next_spec_cycle++) % 6;
    sp->active_spec = order[idx];
    sp->spec_time = 0.0f;
    sp->spec_duration = 5.5f;
    sp->spec_origin = pos;
    sp->spec_yaw = yaw;
    hm_spectacle_add_blast(sp, pos, 14.0f, 0.45f, 0.88f, 1.0f);
    return names[idx];
}

void hm_spectacle_add_blast(hm_spectacle_sys *sp, hm_vec3 pos, float max_rad, float r, float g, float b) {
    for (int i = 0; i < HM_MAX_BLASTS; i++) {
        if (!sp->blasts[i].active) {
            sp->blasts[i] = (hm_blast){ true, pos.x, pos.y + 0.8f, pos.z, 0.6f, max_rad, 0.0f, 0.55f, r, g, b };
            return;
        }
    }
}

void hm_spectacle_add_splatter(hm_spectacle_sys *sp, hm_vec3 pos, float size, bool bloody) {
    hm_splatter *s = &sp->splatters[sp->splatter_cursor];
    sp->splatter_cursor = (sp->splatter_cursor + 1) % HM_MAX_SPLATTERS;
    s->active = true;
    s->x = pos.x;
    s->y = pos.y + 0.07f;
    s->z = pos.z;
    s->size = size;
    s->age = 0.0f;
    if (bloody) { s->r = 0.68f; s->g = 0.06f; s->b = 0.08f; }
    else        { s->r = 0.48f; s->g = 0.85f; s->b = 0.98f; } /* frozen draugr frost shatter */
}

void hm_spectacle_drop_spire(hm_spectacle_sys *sp, const hm_slice *slice, float x, float z) {
    for (int i = 0; i < HM_MAX_ICE_SPIRES; i++) {
        if (!sp->spires[i].active) {
            float gy = hm_slice_height(slice, x, z);
            sp->spires[i] = (hm_ice_spire){ true, x, gy + 36.0f, z, gy, -22.0f, 1.35f, 6.2f, 9.0f };
            return;
        }
    }
}

void hm_spectacle_step(hm_spectacle_sys *sp,
                       const hm_slice *slice,
                       hm_vec3 skier_pos,
                       float *io_skier_speed,
                       bool *out_spire_hit,
                       bool *out_boost_chime,
                       float dt,
                       float time_sec) {
    if (out_spire_hit) *out_spire_hit = false;
    if (out_boost_chime) *out_boost_chime = false;
    sp->dyn_prop_count = 0;

    /* 1. Arena Speed Boosters */
    if (sp->arena_active) {
        for (int i = 0; i < sp->booster_count; i++) {
            hm_vec3 bp = sp->booster_pos[i];
            float pulse = 0.85f + 0.25f * sinf(time_sec * 6.0f + (float)i);
            push_prop(sp, (hm_dyn_prop){ bp.x, bp.y + 0.15f, bp.z, 3.6f, 0.22f, 6.0f, 0, 0, 0.12f, 0.88f, 1.0f, 1.2f * pulse });
            float dx = skier_pos.x - bp.x, dz = skier_pos.z - bp.z;
            if (dx * dx + dz * dz < 4.0f * 4.0f && io_skier_speed && *io_skier_speed < 36.0f) {
                *io_skier_speed += 14.0f * dt;
                if (out_boost_chime) *out_boost_chime = true;
            }
        }
    }

    /* 2. Beaten-Yeti Launch Spectacles (rendered via expressive multi-part dynamic GPU props!) */
    if (sp->active_spec != HM_SPEC_NONE) {
        sp->spec_time += dt;
        float t = sp->spec_time;
        hm_vec3 o = sp->spec_origin;
        if (t >= sp->spec_duration) {
            sp->active_spec = HM_SPEC_NONE;
        } else if (sp->active_spec == HM_SPEC_SAUCER) {
            /* Hovering glowing UFO Saucer + cyan tractor beam + rising Yeti */
            float sy = o.y + 15.0f + (t > 3.2f ? (t - 3.2f) * (t - 3.2f) * 28.0f : sinf(t * 3.0f) * 0.6f);
            float sx = o.x + (t > 3.2f ? (t - 3.2f) * 22.0f : 0.0f);
            push_prop(sp, (hm_dyn_prop){ sx, sy, o.z, 9.5f, 1.4f, 9.5f, t * 2.5f, 0, 0.72f, 0.78f, 0.86f, 0.35f });
            push_prop(sp, (hm_dyn_prop){ sx, sy + 1.2f, o.z, 4.4f, 1.8f, 4.4f, t * 2.5f, 0, 0.35f, 0.96f, 0.88f, 1.4f });
            if (t < 3.4f) {
                /* Tractor beam cone */
                push_prop(sp, (hm_dyn_prop){ sx, o.y + 7.5f, o.z, 3.2f, 14.0f, 3.2f, t * 4.0f, 0, 0.25f, 0.95f, 0.78f, 1.1f });
            }
        } else if (sp->active_spec == HM_SPEC_BIPLANE) {
            /* Vintage crimson Alpine Biplane banking through the sky */
            float along = (t - 1.8f) * 34.0f;
            float fx = sinf(sp->spec_yaw), fz = cosf(sp->spec_yaw);
            float px = o.x + fx * along, py = o.y + 12.0f + sinf(t * 2.0f) * 1.5f + fmaxf(0.0f, t - 2.0f) * 4.5f, pz = o.z + fz * along;
            push_prop(sp, (hm_dyn_prop){ px, py, pz, 1.4f, 1.2f, 6.2f, sp->spec_yaw, 0.12f, 0.82f, 0.16f, 0.14f, 0.15f });
            push_prop(sp, (hm_dyn_prop){ px, py + 0.9f, pz, 9.2f, 0.22f, 1.6f, sp->spec_yaw, 0.12f, 0.92f, 0.88f, 0.76f, 0.0f });
            push_prop(sp, (hm_dyn_prop){ px, py - 0.4f, pz, 8.6f, 0.22f, 1.5f, sp->spec_yaw, 0.12f, 0.92f, 0.88f, 0.76f, 0.0f });
        } else if (sp->active_spec == HM_SPEC_TORNADO) {
            /* Swirling multi-tier snow vortex funnel */
            for (int r = 0; r < 8; r++) {
                float u = (float)r / 7.0f;
                float ang = t * (6.5f - u * 2.5f) + (float)r * 0.9f;
                float wob = (0.4f + u * 1.8f);
                float rad = 1.6f + u * 6.5f;
                push_prop(sp, (hm_dyn_prop){ o.x + cosf(ang) * wob, o.y + 1.5f + u * 22.0f, o.z + sinf(ang) * wob,
                                             rad, 2.6f, rad, ang, 0, 0.82f, 0.89f, 0.96f, 0.22f });
            }
        } else if (sp->active_spec == HM_SPEC_ROBOTARM) {
            /* Giant articulated mechanical arm + alpine parachute canopy */
            float sw = sinf(t * 3.2f) * 0.8f;
            push_prop(sp, (hm_dyn_prop){ o.x, o.y + 3.5f, o.z, 1.6f, 7.0f, 1.6f, sp->spec_yaw, sw * 0.4f, 0.88f, 0.56f, 0.12f, 0.1f });
            push_prop(sp, (hm_dyn_prop){ o.x + sinf(sw) * 4.0f, o.y + 9.5f, o.z, 1.2f, 6.5f, 1.2f, sp->spec_yaw, sw, 0.30f, 0.34f, 0.40f, 0.1f });
            push_prop(sp, (hm_dyn_prop){ o.x + sinf(sw) * 6.5f, o.y + 18.0f + t * 2.5f, o.z, 7.5f, 1.8f, 7.5f, t, 0, 0.95f, 0.32f, 0.22f, 0.2f });
        } else if (sp->active_spec == HM_SPEC_SNOWMAN) {
            /* Towering 14 m Giant Alpine Snowman with top hat & carrot nose */
            float sc = hm_clampf(t * 1.8f, 0.1f, 1.0f);
            push_prop(sp, (hm_dyn_prop){ o.x, o.y + 2.8f * sc, o.z, 5.6f * sc, 5.2f * sc, 5.6f * sc, sp->spec_yaw, 0, 0.92f, 0.95f, 0.99f, 0 });
            push_prop(sp, (hm_dyn_prop){ o.x, o.y + 7.2f * sc, o.z, 4.2f * sc, 4.0f * sc, 4.2f * sc, sp->spec_yaw, 0, 0.94f, 0.96f, 1.00f, 0 });
            push_prop(sp, (hm_dyn_prop){ o.x, o.y + 10.6f * sc, o.z, 2.8f * sc, 2.8f * sc, 2.8f * sc, sp->spec_yaw, 0, 0.95f, 0.97f, 1.00f, 0 });
            push_prop(sp, (hm_dyn_prop){ o.x, o.y + 12.6f * sc, o.z, 2.2f * sc, 1.8f * sc, 2.2f * sc, sp->spec_yaw, 0, 0.12f, 0.12f, 0.15f, 0 });
            push_prop(sp, (hm_dyn_prop){ o.x + sinf(sp->spec_yaw) * 1.8f * sc, o.y + 10.6f * sc, o.z + cosf(sp->spec_yaw) * 1.8f * sc,
                                         0.45f * sc, 0.45f * sc, 1.8f * sc, sp->spec_yaw, 0, 0.96f, 0.44f, 0.08f, 0.2f });
        } else if (sp->active_spec == HM_SPEC_CART) {
            /* Rocket Cart blasting off into the alpine sky */
            float dist = t * t * 14.0f;
            float cx = o.x + sinf(sp->spec_yaw) * dist, cy = o.y + 0.9f + t * t * 6.5f, cz = o.z + cosf(sp->spec_yaw) * dist;
            push_prop(sp, (hm_dyn_prop){ cx, cy, cz, 2.2f, 1.0f, 3.6f, sp->spec_yaw, -0.35f, 0.72f, 0.22f, 0.18f, 0.1f });
            push_prop(sp, (hm_dyn_prop){ cx - sinf(sp->spec_yaw) * 2.2f, cy - 0.3f, cz - cosf(sp->spec_yaw) * 2.2f,
                                         1.2f, 1.2f, 2.8f, sp->spec_yaw, -0.35f, 1.0f, 0.65f, 0.15f, 2.2f });
        }
    }

    /* 3. Frost King Falling Glacial Ice Spires (`LAST` in `slopeOrcs.ts`) */
    for (int i = 0; i < HM_MAX_ICE_SPIRES; i++) {
        hm_ice_spire *is = &sp->spires[i];
        if (!is->active) continue;
        is->life -= dt;
        if (is->life <= 0.0f) { is->active = false; continue; }
        if (is->y > is->target_y) {
            is->vy -= 18.0f * dt;
            is->y += is->vy * dt;
            if (is->y <= is->target_y) {
                is->y = is->target_y;
                hm_spectacle_add_blast(sp, hm_v3(is->x, is->y, is->z), 6.5f, 0.55f, 0.92f, 1.0f);
                float dx = skier_pos.x - is->x, dz = skier_pos.z - is->z;
                if (dx * dx + dz * dz < 4.2f * 4.2f && out_spire_hit) *out_spire_hit = true;
            }
        }
        push_prop(sp, (hm_dyn_prop){ is->x, is->y + is->height * 0.45f, is->z,
                                     is->radius, is->height, is->radius, (float)i * 0.7f, 0.06f,
                                     0.56f, 0.88f, 1.00f, 0.55f });
    }

    /* 4. 3D Blast Shockwave Rings (`slopeBlast.ts`) */
    for (int i = 0; i < HM_MAX_BLASTS; i++) {
        hm_blast *bl = &sp->blasts[i];
        if (!bl->active) continue;
        bl->life += dt;
        if (bl->life >= bl->max_life) { bl->active = false; continue; }
        float u = bl->life / bl->max_life;
        bl->radius = bl->max_radius * (1.0f - (1.0f - u) * (1.0f - u));
        float glow = (1.0f - u) * 2.4f;
        push_prop(sp, (hm_dyn_prop){ bl->x, bl->y, bl->z, bl->radius * 2.0f, 0.35f + (1.0f - u) * 1.4f, bl->radius * 2.0f,
                                     u * 2.0f, 0, bl->r, bl->g, bl->b, glow });
    }

    /* 5. Age Snow Splatters (`slopeSplatter.ts`) & emit nearby decals as thin snow patches */
    for (int i = 0; i < HM_MAX_SPLATTERS; i++) {
        hm_splatter *s = &sp->splatters[i];
        if (!s->active) continue;
        s->age += dt;
        if (s->age > 24.0f) { s->active = false; continue; }
        float dx = s->x - skier_pos.x, dz = s->z - skier_pos.z;
        if (dx * dx + dz * dz < 140.0f * 140.0f) {
            push_prop(sp, (hm_dyn_prop){ s->x, s->y, s->z, s->size, 0.05f, s->size, (float)i, 0, s->r, s->g, s->b, 0.0f });
        }
    }
    (void)slice;
}

void hm_demo_pilot(const hm_slice *slice,
                   const hm_world *world,
                   int run_idx,
                   float skier_x, float skier_z,
                   float skier_heading,
                   float skier_down_s,
                   bool airborne,
                   float *out_steer,
                   bool *out_tuck,
                   bool *out_brake,
                   bool *out_jump,
                   bool *out_grab) {
    *out_steer = 0.0f;
    *out_tuck = true;
    *out_brake = false;
    *out_jump = false;
    *out_grab = false;

    if (run_idx < 0 || run_idx >= slice->run_count) return;
    const hm_run *r = &slice->runs[run_idx];

    if (airborne) {
        /* Execute stylish aerial 360/720 spins & grabs in Demo Mode! */
        *out_steer = 0.72f;
        *out_grab = true;
        *out_tuck = false;
        return;
    }

    /* Look ahead ~32 m down the piste; aim for the nearest upcoming kicker or slalom gate! */
    float target_s = skier_down_s + 32.0f;
    float target_left = 0.0f;
    bool aiming_kicker = false;

    for (int i = 0; i < world->kicker_count; i++) {
        const hm_kicker *k = &world->kickers[i];
        if (k->run_idx != run_idx) continue;
        float ds = k->s - skier_down_s;
        if (ds > 4.0f && ds < 75.0f) {
            target_s = k->s;
            hm_vec2 dtmp; float ks, kl;
            hm_run_frame(r, k->x, k->z, k->s, &ks, &kl, &dtmp);
            target_left = kl;
            aiming_kicker = true;
            break;
        }
    }
    if (!aiming_kicker) {
        for (int i = 0; i < world->gate_count; i++) {
            const hm_gate *g = &world->gates[i];
            if (g->run_idx != run_idx || g->state != HM_GATE_AHEAD) continue;
            float ds = g->s - skier_down_s;
            if (ds > 2.0f && ds < 65.0f) {
                target_s = g->s;
                target_left = g->left;
                break;
            }
        }
    }

    int k = (int)(target_s / fmaxf(r->step, 1.0f));
    if (k < 0) k = 0;
    if (k >= r->count - 2) k = r->count - 2;
    hm_vec2 p0 = r->points[k], p1 = r->points[k + 1];
    float dx = p1.x - p0.x, dz = p1.y - p0.y;
    float seg = fmaxf(sqrtf(dx * dx + dz * dz), 1e-4f);
    float tx = dx / seg, tz = dz / seg;
    float lx = tz, lz = -tx;
    float goal_x = p0.x + lx * target_left;
    float goal_z = p0.y + lz * target_left;

    float desired = atan2f(goal_x - skier_x, goal_z - skier_z);
    float diff = desired - skier_heading;
    while (diff >  3.14159265f) diff -= 6.2831853f;
    while (diff < -3.14159265f) diff += 6.2831853f;

    *out_steer = hm_clampf(diff * 2.2f, -0.88f, 0.88f);
    *out_tuck = (fabsf(diff) < 0.35f);
    *out_brake = (aiming_kicker && (target_s - skier_down_s) < 6.0f && ((int)(target_s) % 2 == 1));
}
