#include "hm_ghost.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void save_path(char *dst, size_t cap) {
    const char *home = getenv("HOME");
    if (home && home[0]) snprintf(dst, cap, "%s/.horsemountain_native.bin", home);
    else snprintf(dst, cap, "/tmp/.horsemountain_native.bin");
}

void hm_score_init(hm_score_sys *sc) {
    memset(sc, 0, sizeof(*sc));
    sc->flow = 1.0f;
    sc->gold = 25; /* pocket coin for the Inn */
    hm_score_load_save(sc);
}

typedef struct {
    uint32_t magic;
    uint32_t version;
    int gold, shards, dungeons_cleared, foes_slain;
    int season_won;
    float best_times[HM_MAX_RUNS_SAVED];
    int   best_scores[HM_MAX_RUNS_SAVED];
    int   best_medals[HM_MAX_RUNS_SAVED];
} hm_save_blob;

void hm_score_load_save(hm_score_sys *sc) {
    char p[512];
    save_path(p, sizeof(p));
    FILE *f = fopen(p, "rb");
    if (!f) return;
    hm_save_blob b;
    if (fread(&b, sizeof(b), 1, f) == 1 && b.magic == 0x484D4E56u && b.version == 1) {
        sc->gold = b.gold;
        sc->shards = b.shards;
        sc->dungeons_cleared = b.dungeons_cleared;
        sc->foes_slain = b.foes_slain;
        sc->season_won = b.season_won != 0;
        for (int i = 0; i < HM_MAX_RUNS_SAVED; i++) {
            sc->best_runs[i].best_time = b.best_times[i];
            sc->best_runs[i].best_score = b.best_scores[i];
            sc->best_runs[i].best_medal = b.best_medals[i];
        }
    }
    fclose(f);
}

void hm_score_write_save(const hm_score_sys *sc) {
    char p[512];
    save_path(p, sizeof(p));
    FILE *f = fopen(p, "wb");
    if (!f) return;
    hm_save_blob b;
    memset(&b, 0, sizeof(b));
    b.magic = 0x484D4E56u;
    b.version = 1;
    b.gold = sc->gold;
    b.shards = sc->shards;
    b.dungeons_cleared = sc->dungeons_cleared;
    b.foes_slain = sc->foes_slain;
    b.season_won = sc->season_won ? 1 : 0;
    for (int i = 0; i < HM_MAX_RUNS_SAVED; i++) {
        b.best_times[i] = sc->best_runs[i].best_time;
        b.best_scores[i] = sc->best_runs[i].best_score;
        b.best_medals[i] = sc->best_runs[i].best_medal;
    }
    fwrite(&b, sizeof(b), 1, f);
    fclose(f);
}

void hm_score_banner(hm_score_sys *sc, const char *title, const char *sub, float duration) {
    snprintf(sc->banner_title, sizeof(sc->banner_title), "%s", title ? title : "");
    snprintf(sc->banner_sub, sizeof(sc->banner_sub), "%s", sub ? sub : "");
    sc->banner_timer = duration;
}

void hm_score_add_points(hm_score_sys *sc, int base_pts, float flow_boost, const char *label) {
    int mult = (int)floorf(sc->flow + 0.01f);
    if (mult < 1) mult = 1;
    int pts = base_pts * mult;
    sc->score += pts;
    sc->flow = hm_clampf(sc->flow + flow_boost, 1.0f, 8.0f);
    sc->flow_timer = 6.5f;
    sc->trick_meter = hm_clampf(sc->trick_meter + flow_boost * 0.14f, 0.0f, 1.0f);
    if (label && label[0]) {
        char sub[128];
        snprintf(sub, sizeof(sub), "+%d pts  (%.1fx Flow)", pts, sc->flow);
        hm_score_banner(sc, label, sub, 2.0f);
    }
}

void hm_score_medal_times(const hm_run *r, float *gold_s, float *silver_s, float *bronze_s) {
    /* Roughly 26 m/s average tucked speed for Gold, 20 m/s Silver, 14 m/s Bronze */
    float len = r->length > 200.0f ? r->length : 1500.0f;
    float g = len / 25.0f;
    if (gold_s)   *gold_s   = g;
    if (silver_s) *silver_s = g * 1.28f;
    if (bronze_s) *bronze_s = g * 1.65f;
}

void hm_score_begin_run(hm_score_sys *sc, const hm_world *world, int run_idx) {
    sc->score = 0;
    sc->flow = 1.0f;
    sc->flow_timer = 0.0f;
    sc->gate_streak = 0;
    sc->gates_hit = 0;
    sc->run_time = 0.0f;
    sc->run_finished = false;
    sc->spin_rad = 0.0f;
    sc->flip_rad = 0.0f;
    sc->grab_held = false;
    sc->rec_count = 0;
    sc->rec_accum = 0.0f;
    sc->near_miss_cd = 0.0f;
    memset(sc->gate_passed, 0, sizeof(sc->gate_passed));

    int gates = 0;
    for (int i = 0; i + 1 < world->pole_count; i += 2) {
        if (world->poles[i].flag_yaw >= 0.0f) gates++;
    }
    sc->gates_total = gates;
    sc->ghost_active = (run_idx >= 0 && run_idx < HM_MAX_RUNS_SAVED && sc->best_runs[run_idx].sample_count > 2);
}

void hm_score_step(hm_score_sys *sc,
                   const hm_slice *slice,
                   const hm_world *world,
                   int active_run,
                   hm_vec3 skier_pos,
                   float skier_heading,
                   float skier_speed,
                   float skier_down_s,
                   bool airborne,
                   bool landed_this_frame,
                   bool steer_l, bool steer_r, bool fwd, bool brake, bool grab,
                   float dt,
                   bool *out_gate_chime,
                   bool *out_trick_chime) {
    if (out_gate_chime) *out_gate_chime = false;
    if (out_trick_chime) *out_trick_chime = false;

    if (sc->banner_timer > 0.0f) {
        sc->banner_timer -= dt;
        if (sc->banner_timer < 0.0f) sc->banner_timer = 0.0f;
    }
    if (sc->near_miss_cd > 0.0f) sc->near_miss_cd -= dt;

    if (!sc->run_finished) {
        sc->run_time += dt;
    }

    /* Flow decay when idle */
    if (sc->flow_timer > 0.0f) {
        sc->flow_timer -= dt;
    } else if (sc->flow > 1.0f) {
        sc->flow = fmaxf(1.0f, sc->flow - dt * 0.65f);
    }

    /* 1. Aerial Trick Accumulation & Landing Evaluation */
    if (airborne) {
        float spin_in = (steer_l ? 1.0f : 0.0f) - (steer_r ? 1.0f : 0.0f);
        float flip_in = (fwd ? 1.0f : 0.0f) - (brake ? 1.0f : 0.0f);
        sc->spin_rad += spin_in * 7.2f * dt;
        sc->flip_rad += flip_in * 6.4f * dt;
        if (grab) sc->grab_held = true;
    } else if (landed_this_frame) {
        int spins = (int)floorf((fabsf(sc->spin_rad) + 0.55f) / 3.14159265f); /* half-turns (180s) */
        int flips = (int)floorf((fabsf(sc->flip_rad) + 0.65f) / 5.2f);
        if (spins > 0 || flips > 0 || sc->grab_held) {
            int pts = spins * 180 + flips * 450 + (sc->grab_held ? 140 : 0);
            char name[64];
            if (flips > 0 && spins > 0) {
                snprintf(name, sizeof(name), "%s %d°%s",
                         sc->flip_rad >= 0.0f ? "Frontflip" : "Backflip",
                         spins * 180, sc->grab_held ? " Grab" : "");
            } else if (flips > 0) {
                snprintf(name, sizeof(name), "%s%s%s",
                         flips >= 2 ? "Double " : "",
                         sc->flip_rad >= 0.0f ? "Frontflip" : "Backflip",
                         sc->grab_held ? " Indy" : "");
            } else if (spins > 0) {
                snprintf(name, sizeof(name), "%d°%s", spins * 180, sc->grab_held ? " Tail Grab" : " Spin");
            } else {
                snprintf(name, sizeof(name), "Spread Eagle Grab");
            }
            hm_score_add_points(sc, pts, 0.55f + 0.25f * (float)(spins + flips), name);
            sc->gold += 2 + spins + flips * 3;
            if (out_trick_chime) *out_trick_chime = true;
        }
        sc->spin_rad = 0.0f;
        sc->flip_rad = 0.0f;
        sc->grab_held = false;
    } else {
        sc->spin_rad = 0.0f;
        sc->flip_rad = 0.0f;
        sc->grab_held = false;
    }

    /* 2. Slalom Gate Detection (paired flagged poles) */
    int gate_idx = 0;
    for (int i = 0; i + 1 < world->pole_count && gate_idx < HM_MAX_POLES / 2; i += 2) {
        const hm_pole_instance *p0 = &world->poles[i];
        const hm_pole_instance *p1 = &world->poles[i + 1];
        if (p0->flag_yaw < 0.0f) continue;
        if (!sc->gate_passed[gate_idx]) {
            float mx = 0.5f * (p0->x + p1->x);
            float mz = 0.5f * (p0->z + p1->z);
            float dx = skier_pos.x - mx, dz = skier_pos.z - mz;
            if (dx * dx + dz * dz < 4.5f * 4.5f) {
                sc->gate_passed[gate_idx] = 1;
                sc->gates_hit++;
                sc->gate_streak++;
                char title[64];
                snprintf(title, sizeof(title), "Gate %d  (%d Streak)", sc->gates_hit, sc->gate_streak);
                hm_score_add_points(sc, 150 + sc->gate_streak * 25, 0.45f, title);
                sc->gold += 1;
                if (out_gate_chime) *out_gate_chime = true;
            }
        }
        gate_idx++;
    }

    /* 3. High-Speed Tree Near-Miss Bonus */
    if (!airborne && skier_speed > 17.0f && sc->near_miss_cd <= 0.0f) {
        for (int i = 0; i < world->visible_tree_count; i++) {
            const hm_tree_instance *t = &world->visible_trees[i];
            float dx = skier_pos.x - t->x, dz = skier_pos.z - t->z;
            float d2 = dx * dx + dz * dz;
            if (d2 > 1.8f * 1.8f && d2 < 4.4f * 4.4f) {
                hm_score_add_points(sc, 100, 0.35f, "Tree Near-Miss!");
                sc->near_miss_cd = 1.6f;
                if (out_gate_chime) *out_gate_chime = true;
                break;
            }
        }
    }

    /* 4. Record Ghost Sample at 10 Hz */
    sc->rec_accum += dt;
    if (!sc->run_finished && sc->rec_accum >= 0.1f && sc->rec_count < HM_GHOST_MAX_SAMPLES) {
        sc->rec_accum -= 0.1f;
        sc->rec_buf[sc->rec_count++] = (hm_ghost_sample){
            sc->run_time, skier_pos.x, skier_pos.y, skier_pos.z, skier_heading
        };
    }

    /* 5. Interpolate Best-Run Ghost */
    if (active_run >= 0 && active_run < HM_MAX_RUNS_SAVED) {
        const hm_ghost_run *gr = &sc->best_runs[active_run];
        if (gr->sample_count > 1) {
            sc->ghost_active = true;
            float t = sc->run_time;
            int idx = (int)(t * 10.0f);
            if (idx < 0) idx = 0;
            if (idx >= gr->sample_count - 1) {
                const hm_ghost_sample *s = &gr->samples[gr->sample_count - 1];
                sc->ghost_x = s->x; sc->ghost_y = s->y; sc->ghost_z = s->z; sc->ghost_heading = s->heading;
            } else {
                const hm_ghost_sample *a = &gr->samples[idx];
                const hm_ghost_sample *b = &gr->samples[idx + 1];
                float f = hm_clampf((t - a->t) / fmaxf(b->t - a->t, 1e-4f), 0.0f, 1.0f);
                sc->ghost_x = hm_lerpf(a->x, b->x, f);
                sc->ghost_y = hm_lerpf(a->y, b->y, f);
                sc->ghost_z = hm_lerpf(a->z, b->z, f);
                sc->ghost_heading = hm_lerpf(a->heading, b->heading, f);
            }
        } else {
            sc->ghost_active = false;
        }
    }

    /* 6. Finish Line & Medal Evaluation */
    if (!sc->run_finished && active_run >= 0 && active_run < slice->run_count) {
        const hm_run *r = &slice->runs[active_run];
        if (skier_down_s >= r->length - 35.0f) {
            sc->run_finished = true;
            float gt, st, bt;
            hm_score_medal_times(r, &gt, &st, &bt);
            int medal = sc->run_time <= gt ? 3 : (sc->run_time <= st ? 2 : (sc->run_time <= bt ? 1 : 0));
            sc->last_medal = medal;
            const char *mname = medal == 3 ? "GOLD MEDAL!" : (medal == 2 ? "SILVER MEDAL!" : (medal == 1 ? "BRONZE MEDAL" : "RUN COMPLETE"));
            char sub[128];
            snprintf(sub, sizeof(sub), "Time %.1fs  (Gold %.0fs)  ·  Score %d  ·  +%d Gold",
                     sc->run_time, gt, sc->score, 15 + medal * 15);
            sc->gold += 15 + medal * 15;
            hm_score_banner(sc, mname, sub, 5.5f);

            if (active_run < HM_MAX_RUNS_SAVED) {
                hm_ghost_run *gr = &sc->best_runs[active_run];
                if (gr->best_time <= 0.0f || sc->run_time < gr->best_time) {
                    gr->best_time = sc->run_time;
                    gr->sample_count = sc->rec_count;
                    memcpy(gr->samples, sc->rec_buf, (size_t)sc->rec_count * sizeof(hm_ghost_sample));
                }
                if (sc->score > gr->best_score) gr->best_score = sc->score;
                if (medal > gr->best_medal) gr->best_medal = medal;
                hm_score_write_save(sc);
            }
        }
    }
}
