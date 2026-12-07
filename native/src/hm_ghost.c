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
    sc->gold = 25;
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

void hm_score_reset_flow(hm_score_sys *sc) {
    sc->flow = 1.0f;
    sc->flow_timer = 0.0f;
    sc->gate_streak = 0;
    sc->spin_rad = 0.0f;
    sc->flip_rad = 0.0f;
    sc->roll_rad = 0.0f;
    sc->auto_spin_rate = 0.0f;
    sc->auto_flip_rate = 0.0f;
    sc->auto_roll_rate = 0.0f;
    sc->grab_held = false;
    sc->grab_kind = 0;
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
    /* Exact `MEDAL` formula from `game/slope.ts` L2730-2741 */
    float len = (r && r->length > 200.0f) ? r->length : 1500.0f;
    float fall = (r && r->drop > 10.0f) ? r->drop : (len * 0.18f);
    float slow = 1.0f;
    if (r && r->id[0]) {
        if (strcmp(r->id, "g2") == 0 || strcmp(r->id, "g2-1") == 0) slow = 1.18f;
        else if (strcmp(r->id, "g2-2") == 0) slow = 1.33f;
        else if (strcmp(r->id, "g2-3") == 0) slow = 1.15f;
        else if (strcmp(r->id, "g2-4") == 0) slow = 1.39f;
        else if (strcmp(r->id, "g2-5") == 0) slow = 1.10f;
        else if (strcmp(r->id, "g2-6") == 0) slow = 1.08f;
        else if (strcmp(r->id, "w2-17") == 0) slow = 1.08f;
    }
    float finish_before = 35.0f;
    float par = ((len - finish_before) / (16.2f + 8.6f * (fall / len))) * slow;
    if (gold_s)   *gold_s   = roundf(par * 1.10f);
    if (silver_s) *silver_s = roundf(par * 1.28f);
    if (bronze_s) *bronze_s = roundf(par * 1.55f);
}

void hm_score_begin_run(hm_score_sys *sc, hm_world *world, int run_idx) {
    sc->score = 0;
    sc->flow = 1.0f;
    sc->flow_timer = 0.0f;
    sc->gate_streak = 0;
    sc->gates_hit = 0;
    sc->gates_missed = 0;
    sc->run_time = 0.0f;
    sc->run_finished = false;
    sc->spin_rad = 0.0f;
    sc->flip_rad = 0.0f;
    sc->roll_rad = 0.0f;
    sc->auto_spin_rate = 0.0f;
    sc->auto_flip_rate = 0.0f;
    sc->auto_roll_rate = 0.0f;
    sc->grab_held = false;
    sc->grab_kind = 0;
    sc->tricks_landed = 0;
    sc->rec_count = 0;
    sc->rec_accum = 0.0f;
    sc->near_miss_cd = 0.0f;

    hm_world_reset_gates(world, run_idx);
    int gates = 0;
    for (int i = 0; i < world->gate_count; i++) {
        if (world->gates[i].run_idx == run_idx) gates++;
    }
    sc->gates_total = gates;
    sc->ghost_active = (run_idx >= 0 && run_idx < HM_MAX_RUNS_SAVED && sc->best_runs[run_idx].sample_count > 2);
}

void hm_score_step(hm_score_sys *sc,
                   const hm_slice *slice,
                   hm_world *world,
                   int active_run,
                   hm_vec3 skier_pos,
                   float skier_heading,
                   float skier_speed,
                   float prev_down_s,
                   float skier_down_s,
                   float skier_left_off,
                   bool airborne,
                   bool landed_this_frame,
                   bool steer_l, bool steer_r, bool fwd, bool brake, bool grab,
                   bool barrel_roll,
                   float dt,
                   bool *out_gate_chime,
                   bool *out_trick_chime,
                   bool *out_bad_landing,
                   bool *out_toggle_switch) {
    if (out_gate_chime) *out_gate_chime = false;
    if (out_trick_chime) *out_trick_chime = false;
    if (out_bad_landing) *out_bad_landing = false;
    if (out_toggle_switch) *out_toggle_switch = false;

    if (sc->banner_timer > 0.0f) {
        sc->banner_timer -= dt;
        if (sc->banner_timer < 0.0f) sc->banner_timer = 0.0f;
    }
    if (sc->near_miss_cd > 0.0f) sc->near_miss_cd -= dt;

    if (!sc->run_finished) {
        sc->run_time += dt;
    }

    if (sc->flow_timer > 0.0f) {
        sc->flow_timer -= dt;
    } else if (sc->flow > 1.0f) {
        sc->flow = fmaxf(1.0f, sc->flow - dt * 0.65f);
    }

    /* 1. Full Aerial Trick Accumulation: Spins (180..900), Back/Frontflips, Corks, Double Corks, Barrel Rolls & 4 Grabs! */
    if (airborne) {
        float spin_in = (steer_l ? 1.0f : 0.0f) - (steer_r ? 1.0f : 0.0f);
        float flip_in = (fwd ? 1.0f : 0.0f) - (brake ? 1.0f : 0.0f);
        float spin_v = sc->auto_spin_rate + spin_in * 6.8f;
        float flip_v = sc->auto_flip_rate + flip_in * 5.8f;
        float roll_v = sc->auto_roll_rate + (barrel_roll ? 6.2f : 0.0f);
        sc->spin_rad += spin_v * dt;
        sc->flip_rad += flip_v * dt;
        sc->roll_rad += roll_v * dt;
        if (grab) {
            sc->grab_held = true;
            if (sc->grab_kind == 0) {
                if (fwd) sc->grab_kind = 1;
                else if (brake) sc->grab_kind = 2;
                else if (steer_l || steer_r) sc->grab_kind = 3;
                else sc->grab_kind = 4;
            }
        }
    } else if (landed_this_frame) {
        float two_pi = 6.2831853f;
        float flip_mod = fmodf(fabsf(sc->flip_rad), two_pi);
        if (flip_mod > 3.14159265f) flip_mod = two_pi - flip_mod;
        float roll_mod = fmodf(fabsf(sc->roll_rad), two_pi);
        if (roll_mod > 3.14159265f) roll_mod = two_pi - roll_mod;
        bool bad_flip = (fabsf(sc->flip_rad) > 0.9f && flip_mod > 1.05f) ||
                        (fabsf(sc->roll_rad) > 0.9f && roll_mod > 1.15f);

        if (bad_flip) {
            if (out_bad_landing) *out_bad_landing = true;
        } else {
            int spins = (int)floorf((fabsf(sc->spin_rad) + 0.65f) / 3.14159265f);
            int flips = (int)floorf((fabsf(sc->flip_rad) + 1.05f) / two_pi);
            int rolls = (int)floorf((fabsf(sc->roll_rad) + 1.15f) / two_pi);
            if ((spins & 1) && out_toggle_switch) *out_toggle_switch = true;

            if (spins > 0 || flips > 0 || rolls > 0 || sc->grab_held) {
                static const char *gnames[5] = { "", " Mute Grab", " Tail Grab", " Spread Eagle", " Layout" };
                const char *gn = (sc->grab_kind >= 1 && sc->grab_kind <= 4) ? gnames[sc->grab_kind] : "";
                int pts = spins * 190 + flips * 480 + rolls * 520 + (sc->grab_held ? 160 : 0);
                char name[64];
                if (rolls > 0) {
                    snprintf(name, sizeof(name), "%sBarrel Roll%s", rolls >= 2 ? "Double " : "", gn);
                } else if (flips > 0 && spins >= 2) {
                    snprintf(name, sizeof(name), "%sCork %d°%s", flips >= 2 ? "Double " : "", spins * 180, gn);
                } else if (flips > 0 && spins > 0) {
                    snprintf(name, sizeof(name), "%s %d°%s", sc->flip_rad >= 0.0f ? "Frontflip" : "Backflip", spins * 180, gn);
                } else if (flips > 0) {
                    snprintf(name, sizeof(name), "%s%s%s", flips >= 2 ? "Double " : "", sc->flip_rad >= 0.0f ? "Frontflip" : "Backflip", gn);
                } else if (spins > 0) {
                    snprintf(name, sizeof(name), "%d°%s%s", spins * 180, (spins & 1) ? " Switch" : "", gn);
                } else {
                    snprintf(name, sizeof(name), "%s", gn[0] ? gn + 1 : "Big Air");
                }
                sc->tricks_landed++;
                hm_score_add_points(sc, pts, 0.55f + 0.25f * (float)(spins + flips + rolls), name);
                sc->gold += 2 + spins + (flips + rolls) * 3;
                if (out_trick_chime) *out_trick_chime = true;
            }
        }
        sc->spin_rad = 0.0f;
        sc->flip_rad = 0.0f;
        sc->roll_rad = 0.0f;
        sc->auto_spin_rate = 0.0f;
        sc->auto_flip_rate = 0.0f;
        sc->auto_roll_rate = 0.0f;
        sc->grab_held = false;
        sc->grab_kind = 0;
    } else {
        sc->spin_rad = 0.0f;
        sc->flip_rad = 0.0f;
        sc->roll_rad = 0.0f;
        sc->auto_spin_rate = 0.0f;
        sc->auto_flip_rate = 0.0f;
        sc->auto_roll_rate = 0.0f;
        sc->grab_held = false;
        sc->grab_kind = 0;
    }

    /* 2. Active-Run Slalom Gate Line-Crossing Check (`Gates.cross` in `slopeGates.ts`) */
    if (skier_down_s > prev_down_s) {
        for (int i = 0; i < world->gate_count; i++) {
            hm_gate *g = &world->gates[i];
            if (g->run_idx != active_run || g->state == HM_GATE_PASSED) continue;
            if (prev_down_s < g->s && skier_down_s >= g->s) {
                bool passed = fabsf(skier_left_off - g->left) <= (g->wide * 0.5f + 0.45f);
                if (passed) {
                    hm_world_set_gate_state(world, i, HM_GATE_PASSED);
                    sc->gates_hit++;
                    sc->gate_streak++;
                    int base = 50 + (sc->gate_streak - 1) * 10;
                    if (base > 150) base = 150;
                    char title[64];
                    snprintf(title, sizeof(title), "Gate %d/%d  (%d Streak)", sc->gates_hit, sc->gates_total, sc->gate_streak);
                    hm_score_add_points(sc, base, 0.40f, title);
                    sc->gold += 1;
                    if (out_gate_chime) *out_gate_chime = true;
                } else if (g->state == HM_GATE_AHEAD) {
                    hm_world_set_gate_state(world, i, HM_GATE_MISSED);
                    sc->gates_missed++;
                    sc->gate_streak = 0;
                }
            }
        }
    }

    /* 3. High-Speed Tree Near-Miss Bonus */
    if (!airborne && skier_speed > 17.0f && sc->near_miss_cd <= 0.0f) {
        for (int i = 0; i < world->visible_tree_count; i++) {
            const hm_tree_instance *t = &world->visible_trees[i];
            float dx = skier_pos.x - t->x, dz = skier_pos.z - t->z;
            float d2 = dx * dx + dz * dz;
            if (d2 > 1.4f * 1.4f && d2 < 4.0f * 4.0f) {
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

    /* 6. Finish Line, Clean Sweep Bonus & Medal Evaluation */
    if (!sc->run_finished && active_run >= 0 && active_run < slice->run_count) {
        const hm_run *r = &slice->runs[active_run];
        if (skier_down_s >= r->length - 35.0f) {
            sc->run_finished = true;
            bool sweep = (sc->gates_total > 0 && sc->gates_hit == sc->gates_total);
            if (sweep) sc->score += 1000;
            float gt, st, bt;
            hm_score_medal_times(r, &gt, &st, &bt);
            int medal = sc->run_time <= gt ? 3 : (sc->run_time <= st ? 2 : (sc->run_time <= bt ? 1 : 0));
            sc->last_medal = medal;
            const char *mname = medal == 3 ? "GOLD MEDAL!" : (medal == 2 ? "SILVER MEDAL!" : (medal == 1 ? "BRONZE MEDAL" : "RUN COMPLETE"));
            char sub[128];
            snprintf(sub, sizeof(sub), "%s · %.1fs (Gold %.0fs) · Gates %d/%d%s · +%d Gold",
                     hm_run_label(r), sc->run_time, gt, sc->gates_hit, sc->gates_total,
                     sweep ? " SWEEP!" : "", 15 + medal * 15);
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
