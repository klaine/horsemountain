#include "hm_models.h"
#include "hm_anim.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void m_push(hm_mesh *m, hm_mesh_vert v) {
    if (m->count >= m->cap) {
        int next = m->cap ? m->cap * 2 : 8192;
        hm_mesh_vert *arr = (hm_mesh_vert *)realloc(m->data, (size_t)next * sizeof(hm_mesh_vert));
        if (!arr) return;
        m->data = arr;
        m->cap = next;
    }
    m->data[m->count++] = v;
}

static void sm_push(hm_skin_mesh *m, hm_skin_vert v) {
    if (m->count >= m->cap) {
        int next = m->cap ? m->cap * 2 : 8192;
        hm_skin_vert *arr = (hm_skin_vert *)realloc(m->data, (size_t)next * sizeof(hm_skin_vert));
        if (!arr) return;
        m->data = arr;
        m->cap = next;
    }
    m->data[m->count++] = v;
}

void hm_mesh_free(hm_mesh *m) {
    if (!m) return;
    free(m->data);
    m->data = NULL;
    m->count = m->cap = 0;
}

void hm_skin_mesh_free(hm_skin_mesh *m) {
    if (!m) return;
    free(m->data);
    m->data = NULL;
    m->count = m->cap = 0;
}

/* ---------------- Smooth Organic Lofted Tube & Ellipsoid Primitives ---------------- */

typedef struct {
    hm_vec3 c;
    float rx, ry;
    float r, g, b;
} loft_ring;

static void add_loft_tube_ex(hm_mesh *m, hm_skin_mesh *sm, const loft_ring *rings, int n_rings, int segs,
                             bool cap_ends, float bone0, float bone1) {
    if (n_rings < 2 || segs < 3) return;
    hm_vec3 *pts = (hm_vec3 *)malloc((size_t)(n_rings * segs) * sizeof(hm_vec3));
    hm_vec3 *nrm = (hm_vec3 *)malloc((size_t)(n_rings * segs) * sizeof(hm_vec3));
    if (!pts || !nrm) { free(pts); free(nrm); return; }

    for (int i = 0; i < n_rings; i++) {
        hm_vec3 tang;
        if (i == 0) tang = hm_v3_sub(rings[1].c, rings[0].c);
        else if (i == n_rings - 1) tang = hm_v3_sub(rings[i].c, rings[i - 1].c);
        else tang = hm_v3_sub(rings[i + 1].c, rings[i - 1].c);
        tang = hm_v3_norm(tang);

        hm_vec3 ref = (fabsf(tang.x) < 0.85f) ? hm_v3(1.0f, 0.0f, 0.0f) : hm_v3(0.0f, 1.0f, 0.0f);
        hm_vec3 side = hm_v3_norm(hm_v3_cross(hm_v3_cross(tang, ref), tang));
        if (hm_v3_len(side) < 0.01f) side = hm_v3(1.0f, 0.0f, 0.0f);
        if (fabsf(tang.x) < 0.85f && side.x < 0.0f) side = hm_v3_scale(side, -1.0f);
        hm_vec3 up = hm_v3_norm(hm_v3_cross(tang, side));

        for (int s = 0; s < segs; s++) {
            float a = (float)s * (2.0f * (float)M_PI) / (float)segs;
            float ca = cosf(a), sa = sinf(a);
            hm_vec3 off = hm_v3_add(hm_v3_scale(side, ca * rings[i].rx),
                                    hm_v3_scale(up,   sa * rings[i].ry));
            pts[i * segs + s] = hm_v3_add(rings[i].c, off);
            hm_vec3 sn = hm_v3_add(hm_v3_scale(side, ca / fmaxf(rings[i].rx, 0.005f)),
                                   hm_v3_scale(up,   sa / fmaxf(rings[i].ry, 0.005f)));
            nrm[i * segs + s] = hm_v3_norm(sn);
        }
    }

    for (int i = 0; i < n_rings - 1; i++) {
        const loft_ring *r0 = &rings[i], *r1 = &rings[i + 1];
        float t0 = (float)i / (float)(n_rings - 1);
        float t1 = (float)(i + 1) / (float)(n_rings - 1);
        for (int s = 0; s < segs; s++) {
            int sn = (s + 1) % segs;
            hm_vec3 p00 = pts[i * segs + s],       n00 = nrm[i * segs + s];
            hm_vec3 p01 = pts[i * segs + sn],      n01 = nrm[i * segs + sn];
            hm_vec3 p10 = pts[(i + 1) * segs + s], n10 = nrm[(i + 1) * segs + s];
            hm_vec3 p11 = pts[(i + 1) * segs + sn],n11 = nrm[(i + 1) * segs + sn];
            if (m) {
                hm_mesh_vert v00 = { p00.x, p00.y, p00.z, n00.x, n00.y, n00.z, r0->r, r0->g, r0->b, 0.0f };
                hm_mesh_vert v01 = { p01.x, p01.y, p01.z, n01.x, n01.y, n01.z, r0->r, r0->g, r0->b, 0.0f };
                hm_mesh_vert v10 = { p10.x, p10.y, p10.z, n10.x, n10.y, n10.z, r1->r, r1->g, r1->b, 0.0f };
                hm_mesh_vert v11 = { p11.x, p11.y, p11.z, n11.x, n11.y, n11.z, r1->r, r1->g, r1->b, 0.0f };
                m_push(m, v00); m_push(m, v10); m_push(m, v01);
                m_push(m, v01); m_push(m, v10); m_push(m, v11);
            }
            if (sm) {
                hm_skin_vert v00 = { p00.x, p00.y, p00.z, n00.x, n00.y, n00.z, r0->r, r0->g, r0->b, 0, bone0, bone1, 1.0f - t0, t0 };
                hm_skin_vert v01 = { p01.x, p01.y, p01.z, n01.x, n01.y, n01.z, r0->r, r0->g, r0->b, 0, bone0, bone1, 1.0f - t0, t0 };
                hm_skin_vert v10 = { p10.x, p10.y, p10.z, n10.x, n10.y, n10.z, r1->r, r1->g, r1->b, 0, bone0, bone1, 1.0f - t1, t1 };
                hm_skin_vert v11 = { p11.x, p11.y, p11.z, n11.x, n11.y, n11.z, r1->r, r1->g, r1->b, 0, bone0, bone1, 1.0f - t1, t1 };
                sm_push(sm, v00); sm_push(sm, v10); sm_push(sm, v01);
                sm_push(sm, v01); sm_push(sm, v10); sm_push(sm, v11);
            }
        }
    }

    if (cap_ends) {
        hm_vec3 t0 = hm_v3_norm(hm_v3_sub(rings[0].c, rings[1].c));
        hm_vec3 t1 = hm_v3_norm(hm_v3_sub(rings[n_rings - 1].c, rings[n_rings - 2].c));
        for (int s = 0; s < segs; s++) {
            int sn = (s + 1) % segs;
            hm_vec3 a0 = pts[s], b0 = pts[sn], c0 = rings[0].c;
            int base = (n_rings - 1) * segs;
            hm_vec3 a1 = pts[base + s], b1 = pts[base + sn], c1 = rings[n_rings - 1].c;
            if (m) {
                m_push(m, (hm_mesh_vert){ c0.x, c0.y, c0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
                m_push(m, (hm_mesh_vert){ b0.x, b0.y, b0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
                m_push(m, (hm_mesh_vert){ a0.x, a0.y, a0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
                m_push(m, (hm_mesh_vert){ c1.x, c1.y, c1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
                m_push(m, (hm_mesh_vert){ a1.x, a1.y, a1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
                m_push(m, (hm_mesh_vert){ b1.x, b1.y, b1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
            }
            if (sm) {
                sm_push(sm, (hm_skin_vert){ c0.x, c0.y, c0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0, bone0, bone0, 1, 0 });
                sm_push(sm, (hm_skin_vert){ b0.x, b0.y, b0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0, bone0, bone0, 1, 0 });
                sm_push(sm, (hm_skin_vert){ a0.x, a0.y, a0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0, bone0, bone0, 1, 0 });
                sm_push(sm, (hm_skin_vert){ c1.x, c1.y, c1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0, bone1, bone1, 1, 0 });
                sm_push(sm, (hm_skin_vert){ a1.x, a1.y, a1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0, bone1, bone1, 1, 0 });
                sm_push(sm, (hm_skin_vert){ b1.x, b1.y, b1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0, bone1, bone1, 1, 0 });
            }
        }
    }
    free(pts);
    free(nrm);
}

static void add_loft_tube(hm_mesh *m, const loft_ring *rings, int n_rings, int segs, bool cap_ends) {
    add_loft_tube_ex(m, NULL, rings, n_rings, segs, cap_ends, 0, 0);
}

static void add_skin_loft(hm_skin_mesh *sm, const loft_ring *rings, int n_rings, int segs, bool cap_ends, float b0, float b1) {
    add_loft_tube_ex(NULL, sm, rings, n_rings, segs, cap_ends, b0, b1);
}

static void add_ellipsoid_ex(hm_mesh *m, hm_skin_mesh *sm, hm_vec3 center, hm_vec3 rad, int stacks, int slices,
                             float r, float g, float b, float emissive, float bone) {
    for (int i = 0; i < stacks; i++) {
        float p0 = (float)M_PI * ((float)i / (float)stacks - 0.5f);
        float p1 = (float)M_PI * ((float)(i + 1) / (float)stacks - 0.5f);
        float cp0 = cosf(p0), sp0 = sinf(p0);
        float cp1 = cosf(p1), sp1 = sinf(p1);
        for (int j = 0; j < slices; j++) {
            float t0 = 2.0f * (float)M_PI * ((float)j / (float)slices);
            float t1 = 2.0f * (float)M_PI * ((float)(j + 1) / (float)slices);
            hm_vec3 d[4] = {
                { cp0 * cosf(t0), sp0, cp0 * sinf(t0) },
                { cp0 * cosf(t1), sp0, cp0 * sinf(t1) },
                { cp1 * cosf(t0), sp1, cp1 * sinf(t0) },
                { cp1 * cosf(t1), sp1, cp1 * sinf(t1) }
            };
            hm_mesh_vert v[4];
            hm_skin_vert sv[4];
            for (int k = 0; k < 4; k++) {
                hm_vec3 p = { center.x + d[k].x * rad.x, center.y + d[k].y * rad.y, center.z + d[k].z * rad.z };
                hm_vec3 n = hm_v3_norm((hm_vec3){ d[k].x / fmaxf(rad.x, 1e-3f), d[k].y / fmaxf(rad.y, 1e-3f), d[k].z / fmaxf(rad.z, 1e-3f) });
                v[k]  = (hm_mesh_vert){ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, emissive };
                sv[k] = (hm_skin_vert){ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, emissive, bone, bone, 1.0f, 0.0f };
            }
            if (m) {
                m_push(m, v[0]); m_push(m, v[2]); m_push(m, v[1]);
                m_push(m, v[1]); m_push(m, v[2]); m_push(m, v[3]);
            }
            if (sm) {
                sm_push(sm, sv[0]); sm_push(sm, sv[2]); sm_push(sm, sv[1]);
                sm_push(sm, sv[1]); sm_push(sm, sv[2]); sm_push(sm, sv[3]);
            }
        }
    }
}

static void add_ellipsoid(hm_mesh *m, hm_vec3 center, hm_vec3 rad, int stacks, int slices,
                          float r, float g, float b, float emissive) {
    add_ellipsoid_ex(m, NULL, center, rad, stacks, slices, r, g, b, emissive, 0);
}

static void add_skin_ellipsoid(hm_skin_mesh *sm, hm_vec3 center, hm_vec3 rad, int stacks, int slices,
                               float r, float g, float b, float emissive, float bone) {
    add_ellipsoid_ex(NULL, sm, center, rad, stacks, slices, r, g, b, emissive, bone);
}

static void add_curved_ski_skin(hm_skin_mesh *sm, float x_off, float z_center, float length, float width,
                                float r, float g, float b, float bone) {
    const int steps = 16;
    loft_ring rings[17];
    for (int i = 0; i <= steps; i++) {
        float u = (float)i / (float)steps;
        float z = z_center + (u - 0.5f) * length;
        float tip_up = (u > 0.80f) ? powf((u - 0.80f) / 0.20f, 2.0f) * 0.16f : 0.0f;
        float tail_up = (u < 0.08f) ? powf((0.08f - u) / 0.08f, 2.0f) * 0.04f : 0.0f;
        float y = 0.016f + tip_up + tail_up;
        float w_scale = (u > 0.90f) ? (1.0f - (u - 0.90f) / 0.11f) : (0.86f + 0.14f * cosf((u - 0.5f) * 6.0f));
        float cr = (u > 0.78f || u < 0.12f) ? r : r * 0.82f;
        float cg = (u > 0.78f || u < 0.12f) ? g : g * 0.82f;
        float cb = (u > 0.78f || u < 0.12f) ? b : b * 0.82f;
        rings[i] = (loft_ring){ hm_v3(x_off, y, z), width * 0.5f * fmaxf(w_scale, 0.12f), 0.014f, cr, cg, cb };
    }
    add_skin_loft(sm, rings, steps + 1, 8, true, bone, bone);
    add_skin_ellipsoid(sm, hm_v3(x_off, 0.055f, z_center - 0.05f), hm_v3(width * 0.48f, 0.038f, 0.18f), 6, 8, 0.14f, 0.15f, 0.18f, 0.0f, bone);
}

/* ---------------- Binary GLB Loader WITH Real `JOINTS_0` & `WEIGHTS_0` Skinning ---------------- */

static const char *find_json_key(const char *s, const char *end, const char *key) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t pl = strlen(pat);
    for (const char *p = s; p + pl < end; p++) {
        if (memcmp(p, pat, pl) == 0) {
            const char *q = p + pl;
            while (q < end && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
            if (q < end && *q == ':') {
                q++;
                while (q < end && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
                return q;
            }
        }
    }
    return NULL;
}

static bool parse_int_val(const char *p, const char *end, int *out) {
    if (!p || p >= end) return false;
    char *ep = NULL;
    long v = strtol(p, &ep, 10);
    if (ep == p) return false;
    *out = (int)v;
    return true;
}

/* Map the 65 UE/Mixamo skeleton joints of `superhero-male.glb` onto our 12 canonical human bones! */
static int map_glb_joint(int j) {
    if (j <= 1) return HM_BONE_PELVIS;
    if (j <= 4 || j == 7 || j == 31) return HM_BONE_TORSO;
    if (j <= 6) return HM_BONE_HEAD;
    if (j == 8) return HM_BONE_UARM_L;
    if (j <= 30) return HM_BONE_FARM_L;
    if (j == 32) return HM_BONE_UARM_R;
    if (j <= 54) return HM_BONE_FARM_R;
    if (j == 55) return HM_BONE_THIGH_L;
    if (j <= 59) return HM_BONE_CALF_L;
    if (j == 60) return HM_BONE_THIGH_R;
    return HM_BONE_CALF_R;
}

typedef struct { int buffer_view, byte_offset, count, comp_type; } glb_accessor;
typedef struct { int byte_offset, byte_length, byte_stride; } glb_view;

typedef enum {
    GLB_POSE_SKIER   = 0,
    GLB_POSE_MOUNTED = 1,
    GLB_POSE_WALKER  = 2
} glb_pose_mode;

static bool load_glb_human_skinned(hm_skin_mesh *out, const char *glb_path, glb_pose_mode mode) {
    if (!glb_path || !glb_path[0]) return false;
    FILE *f = fopen(glb_path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 32) { fclose(f); return false; }

    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return false; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return false; }
    fclose(f);

    uint32_t magic, version, total_len, json_len, json_type;
    memcpy(&magic, buf + 0, 4);
    memcpy(&version, buf + 4, 4);
    memcpy(&total_len, buf + 8, 4);
    memcpy(&json_len, buf + 12, 4);
    memcpy(&json_type, buf + 16, 4);
    if (magic != 0x46546C67u || version != 2 || json_type != 0x4E4F534Au || 20 + json_len + 8 > (uint32_t)sz) {
        free(buf);
        return false;
    }

    const char *json = (const char *)(buf + 20);
    const char *jend = json + json_len;

    uint32_t bin_len, bin_type;
    memcpy(&bin_len, buf + 20 + json_len, 4);
    memcpy(&bin_type, buf + 24 + json_len, 4);
    if (bin_type != 0x004E4942u) { free(buf); return false; }
    const uint8_t *bin = buf + 28 + json_len;

    glb_view views[128];
    int view_count = 0;
    const char *bvp = find_json_key(json, jend, "bufferViews");
    if (bvp && *bvp == '[') {
        const char *p = bvp + 1;
        while (p < jend && *p != ']' && view_count < 128) {
            while (p < jend && *p != '{' && *p != ']') p++;
            if (p >= jend || *p == ']') break;
            const char *os = p; int d = 0;
            while (p < jend) { if (*p == '{') d++; else if (*p == '}') { d--; p++; if (d == 0) break; continue; } p++; }
            glb_view v = { 0, 0, 0 };
            parse_int_val(find_json_key(os, p, "byteOffset"), p, &v.byte_offset);
            parse_int_val(find_json_key(os, p, "byteLength"), p, &v.byte_length);
            parse_int_val(find_json_key(os, p, "byteStride"), p, &v.byte_stride);
            views[view_count++] = v;
        }
    }

    glb_accessor accs[128];
    int acc_count = 0;
    const char *acp = find_json_key(json, jend, "accessors");
    if (acp && *acp == '[') {
        const char *p = acp + 1;
        while (p < jend && *p != ']' && acc_count < 128) {
            while (p < jend && *p != '{' && *p != ']') p++;
            if (p >= jend || *p == ']') break;
            const char *os = p; int d = 0;
            while (p < jend) { if (*p == '{') d++; else if (*p == '}') { d--; p++; if (d == 0) break; continue; } p++; }
            glb_accessor a = { -1, 0, 0, 0 };
            parse_int_val(find_json_key(os, p, "bufferView"), p, &a.buffer_view);
            parse_int_val(find_json_key(os, p, "byteOffset"), p, &a.byte_offset);
            parse_int_val(find_json_key(os, p, "count"), p, &a.count);
            parse_int_val(find_json_key(os, p, "componentType"), p, &a.comp_type);
            accs[acc_count++] = a;
        }
    }

    const char *mp = find_json_key(json, jend, "meshes");
    if (!mp || *mp != '[') { free(buf); return false; }
    const char *p = mp;
    int tris_loaded = 0;

    while (p < jend) {
        const char *ap = find_json_key(p, jend, "attributes");
        if (!ap || *ap != '{') break;
        const char *ao_end = ap; int d = 0;
        while (ao_end < jend) { if (*ao_end == '{') d++; else if (*ao_end == '}') { d--; ao_end++; if (d == 0) break; continue; } ao_end++; }

        int pos_acc = -1, jnt_acc = -1, wgt_acc = -1, idx_acc = -1;
        parse_int_val(find_json_key(ap, ao_end, "POSITION"),  ao_end, &pos_acc);
        parse_int_val(find_json_key(ap, ao_end, "JOINTS_0"),  ao_end, &jnt_acc);
        parse_int_val(find_json_key(ap, ao_end, "WEIGHTS_0"), ao_end, &wgt_acc);
        const char *prim_end = ao_end;
        while (prim_end < jend && *prim_end != '}') prim_end++;
        parse_int_val(find_json_key(ao_end, prim_end, "indices"), prim_end, &idx_acc);
        p = prim_end;

        if (pos_acc < 0 || pos_acc >= acc_count || idx_acc < 0 || idx_acc >= acc_count) continue;
        glb_accessor pa = accs[pos_acc], ia = accs[idx_acc];
        if (pa.buffer_view < 0 || pa.buffer_view >= view_count || ia.buffer_view < 0 || ia.buffer_view >= view_count) continue;

        const uint8_t *p_ptr = bin + views[pa.buffer_view].byte_offset + pa.byte_offset;
        int p_stride = views[pa.buffer_view].byte_stride ? views[pa.buffer_view].byte_stride : 12;
        const uint8_t *j_ptr = NULL, *w_ptr = NULL;
        int j_stride = 4, w_stride = 16, j_comp = 5121;
        if (jnt_acc >= 0 && jnt_acc < acc_count && accs[jnt_acc].buffer_view >= 0) {
            j_comp = accs[jnt_acc].comp_type;
            j_ptr = bin + views[accs[jnt_acc].buffer_view].byte_offset + accs[jnt_acc].byte_offset;
            j_stride = views[accs[jnt_acc].buffer_view].byte_stride ? views[accs[jnt_acc].buffer_view].byte_stride : (j_comp == 5123 ? 8 : 4);
        }
        if (wgt_acc >= 0 && wgt_acc < acc_count && accs[wgt_acc].buffer_view >= 0) {
            w_ptr = bin + views[accs[wgt_acc].buffer_view].byte_offset + accs[wgt_acc].byte_offset;
            w_stride = views[accs[wgt_acc].buffer_view].byte_stride ? views[accs[wgt_acc].buffer_view].byte_stride : 16;
        }
        const uint8_t *i_ptr = bin + views[ia.buffer_view].byte_offset + ia.byte_offset;

        hm_skin_vert *vtmp = (hm_skin_vert *)malloc((size_t)pa.count * sizeof(hm_skin_vert));
        hm_vec3 *naccum = (hm_vec3 *)calloc((size_t)pa.count, sizeof(hm_vec3));
        if (!vtmp || !naccum) { free(vtmp); free(naccum); continue; }

        for (int vi = 0; vi < pa.count; vi++) {
            float fp[3];
            memcpy(fp, p_ptr + (size_t)vi * (size_t)p_stride, 12);
            float x = fp[0], y = fp[1], z = fp[2];

            /* Resolve smooth 2-bone canonical weights from real GLB JOINTS_0 + WEIGHTS_0 */
            int b0 = HM_BONE_TORSO, b1 = HM_BONE_TORSO;
            float bw0 = 1.0f, bw1 = 0.0f;
            if (j_ptr && w_ptr) {
                float w4[4];
                memcpy(w4, w_ptr + (size_t)vi * (size_t)w_stride, 16);
                int raw_j[4];
                if (j_comp == 5123) {
                    uint16_t jj[4];
                    memcpy(jj, j_ptr + (size_t)vi * (size_t)j_stride, 8);
                    for (int k = 0; k < 4; k++) raw_j[k] = map_glb_joint((int)jj[k]);
                } else {
                    const uint8_t *jj = j_ptr + (size_t)vi * (size_t)j_stride;
                    for (int k = 0; k < 4; k++) raw_j[k] = map_glb_joint((int)jj[k]);
                }
                /* Accumulate weights into canonical bones and pick top 2 */
                float accum[12] = { 0 };
                for (int k = 0; k < 4; k++) {
                    if (raw_j[k] >= 0 && raw_j[k] < 12) accum[raw_j[k]] += w4[k];
                }
                float best0 = -1.0f, best1 = -1.0f;
                for (int b = 0; b < 12; b++) {
                    if (accum[b] > best0) { best1 = best0; b1 = b0; best0 = accum[b]; b0 = b; }
                    else if (accum[b] > best1) { best1 = accum[b]; b1 = b; }
                }
                float sum = fmaxf(best0 + fmaxf(best1, 0.0f), 1e-4f);
                bw0 = fmaxf(best0, 0.0f) / sum;
                bw1 = fmaxf(best1, 0.0f) / sum;
            }

            /* Outfit coloration */
            float cr = 0.16f, cg = 0.42f, cb = 0.68f;
            if (y < 0.26f)      { cr = 0.16f; cg = 0.13f; cb = 0.11f; }
            else if (y < 0.92f) { cr = 0.14f; cg = 0.17f; cb = 0.24f; }
            else if (y < 1.00f) { cr = 0.28f; cg = 0.19f; cb = 0.12f; }
            else if (y > 1.56f) {
                if (mode != GLB_POSE_WALKER && y > 1.65f && z > 0.04f && y < 1.74f && fabsf(x) < 0.075f) {
                    cr = 0.10f; cg = 0.12f; cb = 0.18f;
                } else if (y < 1.67f && z > 0.02f) {
                    cr = 0.83f; cg = 0.65f; cb = 0.54f;
                } else {
                    cr = (mode == GLB_POSE_WALKER) ? 0.24f : 0.92f;
                    cg = (mode == GLB_POSE_WALKER) ? 0.30f : 0.94f;
                    cb = (mode == GLB_POSE_WALKER) ? 0.38f : 0.97f;
                }
            } else if (fabsf(x) > 0.68f) {
                cr = 0.15f; cg = 0.14f; cb = 0.16f;
            }

            /* Lower T-pose arms smoothly into base neutral alpine/riding/walking posture */
            if (fabsf(x) > 0.19f && y > 1.15f && y < 1.60f) {
                float sgn = x >= 0.0f ? 1.0f : -1.0f;
                float sh_x = sgn * 0.20f, sh_y = 1.44f, sh_z = -0.02f;
                float ax = fabsf(x) - 0.20f;
                float ay = y - sh_y;
                float az = z - sh_z;
                float w = hm_clampf(ax / 0.10f, 0.0f, 1.0f);
                float ang_dn = (mode == GLB_POSE_WALKER ? 1.32f : (mode == GLB_POSE_MOUNTED ? 0.96f : 1.04f)) * w;
                float ang_fw = (mode == GLB_POSE_WALKER ? 0.22f : (mode == GLB_POSE_MOUNTED ? 0.78f : 0.62f)) * w;
                float rx = ax * cosf(ang_dn) + ay * sinf(ang_dn);
                float ry = -ax * sinf(ang_dn) + ay * cosf(ang_dn);
                float fx = rx * cosf(ang_fw) - az * sinf(ang_fw);
                float fz = rx * sinf(ang_fw) + az * cosf(ang_fw);
                if (ax > 0.30f && mode != GLB_POSE_WALKER) {
                    float ef = hm_clampf((ax - 0.30f) / 0.25f, 0.0f, 1.0f);
                    fz += ef * 0.20f;
                    ry += ef * 0.13f;
                }
                x = sh_x + sgn * fx;
                y = sh_y + ry;
                z = sh_z + fz;
            }

            if (mode == GLB_POSE_MOUNTED) {
                if (y < 0.96f) {
                    float leg_t = hm_clampf((0.96f - y) / 0.96f, 0.0f, 1.0f);
                    float sgn = x >= 0.0f ? 1.0f : -1.0f;
                    x += sgn * (0.21f * sinf(leg_t * 2.1f) + 0.08f * leg_t);
                    float knee = sinf(leg_t * (float)M_PI);
                    z += knee * 0.28f - leg_t * 0.06f;
                    y = 0.96f - leg_t * 0.74f;
                } else {
                    float dy = y - 0.96f;
                    z += dy * 0.20f;
                    y = 0.96f + dy * 0.96f;
                }
                y += 0.52f;
                z -= 0.04f;
            } else if (mode == GLB_POSE_SKIER) {
                if (y < 0.94f) {
                    float t = hm_clampf(y / 0.94f, 0.0f, 1.0f);
                    float knee_fwd = sinf(t * (float)M_PI) * 0.15f;
                    z += knee_fwd;
                    y = y * 0.88f + 0.045f;
                    x += (x >= 0.0f ? 0.055f : -0.055f) * (1.0f - t * 0.5f);
                } else {
                    float dy = y - 0.94f;
                    float lean_ang = 0.18f;
                    float ny_p = dy * cosf(lean_ang) - z * sinf(lean_ang);
                    float nz_p = dy * sinf(lean_ang) + z * cosf(lean_ang);
                    y = 0.87f + ny_p;
                    z = nz_p;
                }
            } else {
                y += 0.01f;
            }

            vtmp[vi] = (hm_skin_vert){ x, y, z, 0, 1, 0, cr, cg, cb, 0.0f, (float)b0, (float)b1, bw0, bw1 };
        }

        /* Pass 1: Area-weighted smooth vertex normals */
        for (int ii = 0; ii + 2 < ia.count; ii += 3) {
            uint32_t i0, i1, i2;
            if (ia.comp_type == 5123) {
                uint16_t a, b, c;
                memcpy(&a, i_ptr + (size_t)(ii + 0) * 2, 2);
                memcpy(&b, i_ptr + (size_t)(ii + 1) * 2, 2);
                memcpy(&c, i_ptr + (size_t)(ii + 2) * 2, 2);
                i0 = a; i1 = b; i2 = c;
            } else {
                memcpy(&i0, i_ptr + (size_t)(ii + 0) * 4, 4);
                memcpy(&i1, i_ptr + (size_t)(ii + 1) * 4, 4);
                memcpy(&i2, i_ptr + (size_t)(ii + 2) * 4, 4);
            }
            if ((int)i0 < pa.count && (int)i1 < pa.count && (int)i2 < pa.count) {
                hm_vec3 ab = hm_v3(vtmp[i1].px - vtmp[i0].px, vtmp[i1].py - vtmp[i0].py, vtmp[i1].pz - vtmp[i0].pz);
                hm_vec3 ac = hm_v3(vtmp[i2].px - vtmp[i0].px, vtmp[i2].py - vtmp[i0].py, vtmp[i2].pz - vtmp[i0].pz);
                hm_vec3 fn = hm_v3_cross(ab, ac);
                naccum[i0] = hm_v3_add(naccum[i0], fn);
                naccum[i1] = hm_v3_add(naccum[i1], fn);
                naccum[i2] = hm_v3_add(naccum[i2], fn);
            }
        }
        for (int vi = 0; vi < pa.count; vi++) {
            hm_vec3 n = hm_v3_norm(naccum[vi]);
            vtmp[vi].nx = n.x; vtmp[vi].ny = n.y; vtmp[vi].nz = n.z;
        }

        /* Pass 2: Emit smooth GPU-skinned triangles */
        for (int ii = 0; ii + 2 < ia.count; ii += 3) {
            uint32_t i0, i1, i2;
            if (ia.comp_type == 5123) {
                uint16_t a, b, c;
                memcpy(&a, i_ptr + (size_t)(ii + 0) * 2, 2);
                memcpy(&b, i_ptr + (size_t)(ii + 1) * 2, 2);
                memcpy(&c, i_ptr + (size_t)(ii + 2) * 2, 2);
                i0 = a; i1 = b; i2 = c;
            } else {
                memcpy(&i0, i_ptr + (size_t)(ii + 0) * 4, 4);
                memcpy(&i1, i_ptr + (size_t)(ii + 1) * 4, 4);
                memcpy(&i2, i_ptr + (size_t)(ii + 2) * 4, 4);
            }
            if ((int)i0 < pa.count && (int)i1 < pa.count && (int)i2 < pa.count) {
                sm_push(out, vtmp[i0]);
                sm_push(out, vtmp[i1]);
                sm_push(out, vtmp[i2]);
                tris_loaded++;
            }
        }

        free(vtmp);
        free(naccum);
    }

    free(buf);
    return tris_loaded > 500;
}

/* ---------------- Public Skinned Character, Mount & Held 3D Weapon Builders ---------------- */

void hm_models_build_skier(hm_skin_mesh *out, const char *glb_path) {
    memset(out, 0, sizeof(*out));
    add_curved_ski_skin(out, -0.19f, 0.05f, 1.88f, 0.11f, 0.86f, 0.16f, 0.14f, (float)HM_BONE_ROOT);
    add_curved_ski_skin(out,  0.19f, 0.05f, 1.88f, 0.11f, 0.86f, 0.16f, 0.14f, (float)HM_BONE_ROOT);

    /* Ski poles skinned to Left/Right Forearm bones so they move naturally with grabs & carves! */
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s * 0.44f;
        float b = (s > 0) ? (float)HM_BONE_FARM_L : (float)HM_BONE_FARM_R;
        loft_ring pr[2] = {
            { hm_v3(sx, 0.86f, 0.36f), 0.015f, 0.015f, 0.18f, 0.20f, 0.24f },
            { hm_v3(sx * 1.18f, 0.34f, -0.78f), 0.008f, 0.008f, 0.18f, 0.20f, 0.24f }
        };
        add_skin_loft(out, pr, 2, 6, true, b, b);
        add_skin_ellipsoid(out, hm_v3(sx * 1.15f, 0.40f, -0.68f), hm_v3(0.05f, 0.05f, 0.015f), 5, 8, 0.12f, 0.12f, 0.14f, 0.0f, b);
    }

    if (!load_glb_human_skinned(out, glb_path, GLB_POSE_SKIER)) {
        add_skin_ellipsoid(out, hm_v3(0, 1.12f, 0.05f), hm_v3(0.24f, 0.36f, 0.18f), 10, 14, 0.16f, 0.42f, 0.68f, 0, (float)HM_BONE_TORSO);
        add_skin_ellipsoid(out, hm_v3(0, 1.62f, 0.12f), hm_v3(0.14f, 0.15f, 0.15f), 10, 14, 0.93f, 0.94f, 0.97f, 0, (float)HM_BONE_HEAD);
    }
}

void hm_models_build_walker(hm_skin_mesh *out, const char *glb_path) {
    memset(out, 0, sizeof(*out));
    if (!load_glb_human_skinned(out, glb_path, GLB_POSE_WALKER)) {
        add_skin_ellipsoid(out, hm_v3(0, 1.12f, 0.0f), hm_v3(0.24f, 0.38f, 0.17f), 10, 14, 0.16f, 0.42f, 0.68f, 0, (float)HM_BONE_TORSO);
        add_skin_ellipsoid(out, hm_v3(0, 1.66f, 0.02f), hm_v3(0.13f, 0.15f, 0.14f), 10, 14, 0.83f, 0.65f, 0.54f, 0, (float)HM_BONE_HEAD);
    }
    /* Sword held in right hand when fighting in dungeon / on foot */
    loft_ring sw[4] = {
        { hm_v3(-0.30f, 0.82f, 0.06f), 0.022f, 0.022f, 0.28f, 0.18f, 0.10f },
        { hm_v3(-0.30f, 0.84f, 0.20f), 0.10f,  0.024f, 0.82f, 0.68f, 0.28f },
        { hm_v3(-0.30f, 0.96f, 0.82f), 0.036f, 0.012f, 0.78f, 0.84f, 0.90f },
        { hm_v3(-0.30f, 1.02f, 1.06f), 0.006f, 0.006f, 0.88f, 0.92f, 0.96f }
    };
    add_skin_loft(out, sw, 4, 6, true, (float)HM_BONE_FARM_R, (float)HM_BONE_FARM_R);
}

void hm_models_build_horse(hm_skin_mesh *out, const char *glb_path, bool with_rider) {
    memset(out, 0, sizeof(*out));
    const float br = 0.45f, bg = 0.23f, bb = 0.12f;
    const float dr = 0.18f, dg = 0.10f, db = 0.06f;

    add_curved_ski_skin(out, -0.22f, 0.06f, 2.45f, 0.15f, 0.84f, 0.18f, 0.14f, (float)HM_BONE_H_SKIS);
    add_curved_ski_skin(out,  0.22f, 0.06f, 2.45f, 0.15f, 0.84f, 0.18f, 0.14f, (float)HM_BONE_H_SKIS);

    const loft_ring trunk[10] = {
        { hm_v3(0, 1.24f, -0.86f), 0.08f, 0.09f, br * 0.85f, bg * 0.85f, bb * 0.85f },
        { hm_v3(0, 1.29f, -0.76f), 0.22f, 0.22f, br * 0.92f, bg * 0.92f, bb * 0.92f },
        { hm_v3(0, 1.34f, -0.56f), 0.28f, 0.27f, br,         bg,         bb         },
        { hm_v3(0, 1.31f, -0.26f), 0.25f, 0.26f, br,         bg,         bb         },
        { hm_v3(0, 1.23f,  0.02f), 0.28f, 0.32f, br * 1.04f, bg * 1.04f, bb * 1.04f },
        { hm_v3(0, 1.27f,  0.34f), 0.27f, 0.34f, br,         bg,         bb         },
        { hm_v3(0, 1.25f,  0.56f), 0.24f, 0.29f, br * 0.96f, bg * 0.96f, bb * 0.96f },
        { hm_v3(0, 1.19f,  0.72f), 0.19f, 0.22f, br * 0.92f, bg * 0.92f, bb * 0.92f },
        { hm_v3(0, 1.16f,  0.80f), 0.12f, 0.14f, br * 0.88f, bg * 0.88f, bb * 0.88f },
        { hm_v3(0, 1.16f,  0.84f), 0.04f, 0.05f, br * 0.85f, bg * 0.85f, bb * 0.85f }
    };
    add_skin_loft(out, trunk, 10, 18, true, (float)HM_BONE_H_BARREL, (float)HM_BONE_H_BARREL);
    add_skin_ellipsoid(out, hm_v3(0, 1.47f, 0.38f), hm_v3(0.11f, 0.11f, 0.24f), 8, 12, br, bg, bb, 0, (float)HM_BONE_H_BARREL);

    const loft_ring neck[7] = {
        { hm_v3(0, 1.26f, 0.48f), 0.21f, 0.26f, br,         bg,         bb         },
        { hm_v3(0, 1.38f, 0.64f), 0.18f, 0.24f, br,         bg,         bb         },
        { hm_v3(0, 1.54f, 0.80f), 0.15f, 0.21f, br,         bg,         bb         },
        { hm_v3(0, 1.72f, 0.94f), 0.13f, 0.18f, br * 0.98f, bg * 0.98f, bb * 0.98f },
        { hm_v3(0, 1.88f, 1.05f), 0.11f, 0.15f, br * 0.96f, bg * 0.96f, bb * 0.96f },
        { hm_v3(0, 1.99f, 1.12f), 0.10f, 0.13f, br * 0.94f, bg * 0.94f, bb * 0.94f },
        { hm_v3(0, 2.04f, 1.15f), 0.08f, 0.10f, br * 0.92f, bg * 0.92f, bb * 0.92f }
    };
    add_skin_loft(out, neck, 7, 14, true, (float)HM_BONE_H_BARREL, (float)HM_BONE_H_NECK);

    const loft_ring head[6] = {
        { hm_v3(0, 2.05f, 1.10f), 0.09f, 0.11f, br,         bg,         bb         },
        { hm_v3(0, 1.98f, 1.20f), 0.12f, 0.15f, br,         bg,         bb         },
        { hm_v3(0, 1.89f, 1.35f), 0.09f, 0.11f, br * 0.95f, bg * 0.95f, bb * 0.95f },
        { hm_v3(0, 1.80f, 1.50f), 0.075f,0.085f,br * 0.80f, bg * 0.80f, bb * 0.80f },
        { hm_v3(0, 1.74f, 1.60f), 0.072f,0.078f,dr * 1.15f, dg * 1.15f, db * 1.15f },
        { hm_v3(0, 1.72f, 1.64f), 0.045f,0.050f,dr,         dg,         db         }
    };
    add_skin_loft(out, head, 6, 12, true, (float)HM_BONE_H_HEAD, (float)HM_BONE_H_HEAD);

    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[3] = {
            { hm_v3(sx * 0.065f, 2.07f, 1.12f), 0.026f, 0.032f, br, bg, bb },
            { hm_v3(sx * 0.085f, 2.18f, 1.14f), 0.020f, 0.024f, br * 0.9f, bg * 0.9f, bb * 0.9f },
            { hm_v3(sx * 0.092f, 2.26f, 1.16f), 0.005f, 0.006f, dr, dg, db }
        };
        add_skin_loft(out, ear, 3, 8, true, (float)HM_BONE_H_HEAD, (float)HM_BONE_H_HEAD);
        add_skin_ellipsoid(out, hm_v3(sx * 0.098f, 1.98f, 1.27f), hm_v3(0.022f, 0.022f, 0.026f), 6, 8, 0.05f, 0.04f, 0.04f, 0, (float)HM_BONE_H_HEAD);

        float bu_f = (s > 0) ? (float)HM_BONE_H_FORE_UL : (float)HM_BONE_H_FORE_UR;
        float bl_f = (s > 0) ? (float)HM_BONE_H_FORE_LL : (float)HM_BONE_H_FORE_LR;
        loft_ring fore_u[4] = {
            { hm_v3(sx * 0.19f, 1.24f, 0.54f), 0.11f,  0.13f,  br,         bg,         bb         },
            { hm_v3(sx * 0.21f, 0.98f, 0.56f), 0.082f, 0.095f, br * 0.95f, bg * 0.95f, bb * 0.95f },
            { hm_v3(sx * 0.21f, 0.74f, 0.62f), 0.062f, 0.068f, br * 0.85f, bg * 0.85f, bb * 0.85f },
            { hm_v3(sx * 0.21f, 0.52f, 0.65f), 0.052f, 0.054f, dr * 1.4f,  dg * 1.4f,  db * 1.4f  }
        };
        loft_ring fore_l[5] = {
            { hm_v3(sx * 0.21f, 0.52f, 0.65f), 0.052f, 0.054f, dr * 1.4f,  dg * 1.4f,  db * 1.4f  },
            { hm_v3(sx * 0.21f, 0.27f, 0.65f), 0.038f, 0.042f, dr,         dg,         db         },
            { hm_v3(sx * 0.21f, 0.16f, 0.65f), 0.044f, 0.046f, dr,         dg,         db         },
            { hm_v3(sx * 0.21f, 0.08f, 0.70f), 0.048f, 0.052f, 0.10f,      0.09f,      0.08f      },
            { hm_v3(sx * 0.21f, 0.025f,0.72f), 0.058f, 0.062f, 0.08f,      0.08f,      0.08f      }
        };
        add_skin_loft(out, fore_u, 4, 10, true, bu_f, bu_f);
        add_skin_loft(out, fore_l, 5, 10, true, bl_f, bl_f);

        float bu_h = (s > 0) ? (float)HM_BONE_H_HIND_UL : (float)HM_BONE_H_HIND_UR;
        float bl_h = (s > 0) ? (float)HM_BONE_H_HIND_LL : (float)HM_BONE_H_HIND_LR;
        loft_ring hind_u[4] = {
            { hm_v3(sx * 0.19f, 1.24f, -0.56f), 0.135f, 0.17f,  br,         bg,         bb         },
            { hm_v3(sx * 0.21f, 0.96f, -0.50f), 0.095f, 0.115f, br * 0.96f, bg * 0.96f, bb * 0.96f },
            { hm_v3(sx * 0.21f, 0.74f, -0.62f), 0.070f, 0.084f, br * 0.85f, bg * 0.85f, bb * 0.85f },
            { hm_v3(sx * 0.21f, 0.54f, -0.68f), 0.054f, 0.062f, dr * 1.4f,  dg * 1.4f,  db * 1.4f  }
        };
        loft_ring hind_l[5] = {
            { hm_v3(sx * 0.21f, 0.54f, -0.68f), 0.054f, 0.062f, dr * 1.4f,  dg * 1.4f,  db * 1.4f  },
            { hm_v3(sx * 0.21f, 0.27f, -0.63f), 0.040f, 0.044f, dr,         dg,         db         },
            { hm_v3(sx * 0.21f, 0.16f, -0.62f), 0.045f, 0.048f, dr,         dg,         db         },
            { hm_v3(sx * 0.21f, 0.08f, -0.57f), 0.050f, 0.054f, 0.10f,      0.09f,      0.08f      },
            { hm_v3(sx * 0.21f, 0.025f,-0.55f), 0.058f, 0.062f, 0.08f,      0.08f,      0.08f      }
        };
        add_skin_loft(out, hind_u, 4, 10, true, bu_h, bu_h);
        add_skin_loft(out, hind_l, 5, 10, true, bl_h, bl_h);
    }

    const loft_ring mane[6] = {
        { hm_v3(0.03f, 2.08f, 1.08f), 0.035f, 0.06f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.05f, 1.94f, 0.94f), 0.045f, 0.09f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.06f, 1.78f, 0.78f), 0.050f, 0.10f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.06f, 1.62f, 0.62f), 0.048f, 0.09f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.05f, 1.50f, 0.46f), 0.040f, 0.07f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.03f, 1.46f, 0.34f), 0.020f, 0.04f, 0.09f, 0.06f, 0.05f }
    };
    add_skin_loft(out, mane, 6, 8, true, (float)HM_BONE_H_NECK, (float)HM_BONE_H_BARREL);

    const loft_ring tail[6] = {
        { hm_v3(0, 1.40f, -0.80f), 0.055f, 0.055f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0, 1.32f, -0.94f), 0.075f, 0.080f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 1.12f, -1.04f), 0.092f, 0.095f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 0.86f, -1.10f), 0.085f, 0.090f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 0.60f, -1.14f), 0.062f, 0.065f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 0.42f, -1.18f), 0.022f, 0.024f, 0.08f, 0.05f, 0.04f }
    };
    add_skin_loft(out, tail, 6, 10, true, (float)HM_BONE_H_TAIL, (float)HM_BONE_H_TAIL);

    if (with_rider) {
        add_skin_ellipsoid(out, hm_v3(0, 1.46f, -0.04f), hm_v3(0.32f, 0.12f, 0.36f), 8, 14, 0.56f, 0.14f, 0.14f, 0, (float)HM_BONE_H_BARREL);
        add_skin_ellipsoid(out, hm_v3(0, 1.54f, -0.05f), hm_v3(0.26f, 0.09f, 0.28f), 8, 14, 0.22f, 0.12f, 0.07f, 0, (float)HM_BONE_H_BARREL);
        for (int s = -1; s <= 1; s += 2) {
            float sx = (float)s;
            loft_ring rein[3] = {
                { hm_v3(sx * 0.08f, 1.76f, 1.52f), 0.010f, 0.010f, 0.18f, 0.11f, 0.07f },
                { hm_v3(sx * 0.24f, 1.62f, 0.92f), 0.010f, 0.010f, 0.18f, 0.11f, 0.07f },
                { hm_v3(sx * 0.38f, 1.62f, 0.42f), 0.010f, 0.010f, 0.18f, 0.11f, 0.07f }
            };
            add_skin_loft(out, rein, 3, 6, true, (float)HM_BONE_H_HEAD, (float)HM_BONE_TORSO);
        }
        if (!load_glb_human_skinned(out, glb_path, GLB_POSE_MOUNTED)) {
            add_skin_ellipsoid(out, hm_v3(0, 1.98f, 0.02f), hm_v3(0.24f, 0.34f, 0.18f), 10, 14, 0.16f, 0.42f, 0.68f, 0, (float)HM_BONE_TORSO);
            add_skin_ellipsoid(out, hm_v3(0, 2.46f, 0.10f), hm_v3(0.14f, 0.15f, 0.15f), 10, 14, 0.93f, 0.94f, 0.97f, 0, (float)HM_BONE_HEAD);
        }
    }
}

void hm_models_build_weapon(hm_skin_mesh *out, int weapon_kind, bool mounted) {
    memset(out, 0, sizeof(*out));
    float b = (float)HM_BONE_FARM_R;
    float hx = -0.36f, hy = mounted ? 1.50f : 0.96f, hz = 0.44f;

    if (weapon_kind == 0) {
        /* Tommy Gun (`slopeGun.ts`): walnut buttstock, blued steel receiver, finned barrel & iconic drum magazine! */
        loft_ring body[4] = {
            { hm_v3(hx, hy - 0.04f, hz - 0.28f), 0.028f, 0.055f, 0.38f, 0.22f, 0.11f }, /* walnut stock */
            { hm_v3(hx, hy + 0.01f, hz + 0.02f), 0.032f, 0.042f, 0.16f, 0.17f, 0.20f }, /* steel receiver */
            { hm_v3(hx, hy + 0.02f, hz + 0.34f), 0.020f, 0.020f, 0.18f, 0.19f, 0.22f }, /* finned barrel */
            { hm_v3(hx, hy + 0.02f, hz + 0.62f), 0.015f, 0.015f, 0.14f, 0.15f, 0.17f }  /* muzzle */
        };
        add_skin_loft(out, body, 4, 8, true, b, b);
        /* Round drum magazine under receiver */
        add_skin_ellipsoid(out, hm_v3(hx, hy - 0.07f, hz + 0.14f), hm_v3(0.095f, 0.095f, 0.036f), 6, 10, 0.16f, 0.17f, 0.20f, 0.0f, b);
    } else if (weapon_kind == 1) {
        /* Frost Crossbow: timber stock, curved steel prod & glowing cyan frost bolt */
        loft_ring stock[3] = {
            { hm_v3(hx, hy, hz - 0.20f), 0.030f, 0.036f, 0.36f, 0.23f, 0.12f },
            { hm_v3(hx, hy + 0.02f, hz + 0.25f), 0.026f, 0.030f, 0.38f, 0.25f, 0.14f },
            { hm_v3(hx, hy + 0.02f, hz + 0.50f), 0.018f, 0.020f, 0.45f, 0.52f, 0.60f }
        };
        add_skin_loft(out, stock, 3, 6, true, b, b);
        loft_ring bow[5] = {
            { hm_v3(hx - 0.42f, hy + 0.02f, hz + 0.32f), 0.014f, 0.018f, 0.62f, 0.85f, 0.98f },
            { hm_v3(hx - 0.22f, hy + 0.02f, hz + 0.46f), 0.020f, 0.024f, 0.45f, 0.65f, 0.82f },
            { hm_v3(hx,         hy + 0.02f, hz + 0.50f), 0.026f, 0.028f, 0.35f, 0.48f, 0.62f },
            { hm_v3(hx + 0.22f, hy + 0.02f, hz + 0.46f), 0.020f, 0.024f, 0.45f, 0.65f, 0.82f },
            { hm_v3(hx + 0.42f, hy + 0.02f, hz + 0.32f), 0.014f, 0.018f, 0.62f, 0.85f, 0.98f }
        };
        add_skin_loft(out, bow, 5, 6, true, b, b);
        add_skin_ellipsoid(out, hm_v3(hx, hy + 0.045f, hz + 0.48f), hm_v3(0.016f, 0.016f, 0.16f), 5, 6, 0.55f, 0.95f, 1.0f, 1.5f, b);
    } else if (weapon_kind == 2) {
        /* Dragon Flamer: brass canister, heavy nozzle & glowing amber pilot flame */
        loft_ring fl[3] = {
            { hm_v3(hx, hy, hz - 0.12f), 0.065f, 0.065f, 0.65f, 0.34f, 0.12f },
            { hm_v3(hx, hy, hz + 0.28f), 0.045f, 0.045f, 0.32f, 0.26f, 0.20f },
            { hm_v3(hx, hy, hz + 0.62f), 0.055f, 0.055f, 0.24f, 0.20f, 0.18f }
        };
        add_skin_loft(out, fl, 3, 8, true, b, b);
        add_skin_ellipsoid(out, hm_v3(hx, hy + 0.01f, hz + 0.68f), hm_v3(0.042f, 0.042f, 0.065f), 6, 8, 1.0f, 0.58f, 0.14f, 2.0f, b);
    } else if (weapon_kind == 3) {
        /* Avalanche Rocket Launcher: heavy olive-steel launch tube + crimson warhead */
        loft_ring tube[3] = {
            { hm_v3(hx, hy + 0.06f, hz - 0.42f), 0.072f, 0.072f, 0.26f, 0.30f, 0.24f },
            { hm_v3(hx, hy + 0.06f, hz + 0.20f), 0.075f, 0.075f, 0.28f, 0.32f, 0.26f },
            { hm_v3(hx, hy + 0.06f, hz + 0.64f), 0.080f, 0.080f, 0.22f, 0.24f, 0.22f }
        };
        add_skin_loft(out, tube, 3, 10, true, b, b);
        add_skin_ellipsoid(out, hm_v3(hx, hy + 0.06f, hz + 0.72f), hm_v3(0.062f, 0.062f, 0.14f), 6, 8, 0.90f, 0.20f, 0.16f, 0.6f, b);
    } else {
        /* Runed Greatsword: gilded crossguard + broad frost-runed silver blade */
        loft_ring sw[4] = {
            { hm_v3(hx, hy, hz - 0.12f), 0.024f, 0.024f, 0.30f, 0.20f, 0.12f },
            { hm_v3(hx, hy, hz + 0.08f), 0.14f,  0.028f, 0.88f, 0.70f, 0.24f },
            { hm_v3(hx, hy + 0.12f, hz + 0.92f), 0.052f, 0.016f, 0.74f, 0.92f, 1.00f },
            { hm_v3(hx, hy + 0.18f, hz + 1.24f), 0.008f, 0.008f, 0.92f, 0.98f, 1.00f }
        };
        add_skin_loft(out, sw, 4, 6, true, b, b);
    }
}

/* ---------------- 6 Distinct Sculpted 3D Foe Archetypes (`game/slopeFoes.ts`) + NPC ---------------- */

static void build_orc(hm_mesh *out) {
    const loft_ring torso[5] = {
        { hm_v3(0, 0.72f, -0.04f), 0.25f, 0.22f, 0.32f, 0.26f, 0.20f },
        { hm_v3(0, 1.00f,  0.02f), 0.34f, 0.26f, 0.36f, 0.31f, 0.25f },
        { hm_v3(0, 1.32f,  0.10f), 0.40f, 0.29f, 0.40f, 0.35f, 0.29f },
        { hm_v3(0, 1.54f,  0.16f), 0.32f, 0.24f, 0.48f, 0.60f, 0.32f },
        { hm_v3(0, 1.62f,  0.20f), 0.16f, 0.15f, 0.48f, 0.60f, 0.32f }
    };
    add_loft_tube(out, torso, 5, 12, true);
    add_ellipsoid(out, hm_v3(0, 1.76f, 0.26f), hm_v3(0.20f, 0.21f, 0.21f), 8, 12, 0.48f, 0.60f, 0.32f, 0);

    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[2] = { { hm_v3(sx * 0.18f, 1.78f, 0.24f), 0.045f, 0.035f, 0.48f, 0.60f, 0.32f },
                             { hm_v3(sx * 0.34f, 1.84f, 0.20f), 0.010f, 0.010f, 0.44f, 0.56f, 0.28f } };
        add_loft_tube(out, ear, 2, 6, true);
        loft_ring tusk[2] = { { hm_v3(sx * 0.06f, 1.66f, 0.42f), 0.022f, 0.022f, 0.94f, 0.91f, 0.80f },
                              { hm_v3(sx * 0.08f, 1.76f, 0.46f), 0.006f, 0.006f, 0.98f, 0.96f, 0.88f } };
        add_loft_tube(out, tusk, 2, 6, true);
        add_ellipsoid(out, hm_v3(sx * 0.07f, 1.80f, 0.45f), hm_v3(0.025f, 0.018f, 0.018f), 5, 6, 1.0f, 0.70f, 0.15f, 1.4f);

        loft_ring leg[4] = {
            { hm_v3(sx * 0.20f, 0.78f, 0.00f), 0.14f, 0.15f, 0.26f, 0.23f, 0.20f },
            { hm_v3(sx * 0.23f, 0.44f, 0.09f), 0.11f, 0.12f, 0.26f, 0.23f, 0.20f },
            { hm_v3(sx * 0.22f, 0.12f, 0.00f), 0.09f, 0.10f, 0.17f, 0.14f, 0.11f },
            { hm_v3(sx * 0.22f, 0.02f, 0.08f), 0.11f, 0.07f, 0.15f, 0.12f, 0.10f }
        };
        add_loft_tube(out, leg, 4, 8, true);
        add_ellipsoid(out, hm_v3(sx * 0.44f, 1.44f, 0.12f), hm_v3(0.16f, 0.14f, 0.16f), 6, 8, 0.34f, 0.32f, 0.30f, 0);
        loft_ring arm[3] = {
            { hm_v3(sx * 0.45f, 1.38f, 0.14f), 0.11f, 0.11f, 0.48f, 0.60f, 0.32f },
            { hm_v3(sx * 0.50f, 1.04f, 0.26f), 0.095f, 0.095f, 0.46f, 0.58f, 0.30f },
            { hm_v3(sx * 0.44f, 0.80f, 0.46f), 0.09f, 0.09f, 0.44f, 0.55f, 0.28f }
        };
        add_loft_tube(out, arm, 3, 8, true);
    }
    loft_ring blade[3] = {
        { hm_v3(0.44f, 0.80f, 0.50f), 0.025f, 0.04f, 0.25f, 0.18f, 0.12f },
        { hm_v3(0.44f, 0.92f, 0.96f), 0.020f, 0.11f, 0.52f, 0.54f, 0.56f },
        { hm_v3(0.44f, 0.96f, 1.24f), 0.008f, 0.07f, 0.60f, 0.62f, 0.65f }
    };
    add_loft_tube(out, blade, 3, 6, true);
}

static void build_goblin_sled(hm_mesh *out) {
    const loft_ring tray[5] = {
        { hm_v3(0, 0.18f, -0.78f), 0.46f, 0.045f, 0.68f, 0.70f, 0.74f },
        { hm_v3(0, 0.06f, -0.42f), 0.58f, 0.040f, 0.74f, 0.76f, 0.80f },
        { hm_v3(0, 0.05f,  0.00f), 0.62f, 0.040f, 0.78f, 0.80f, 0.84f },
        { hm_v3(0, 0.07f,  0.46f), 0.56f, 0.040f, 0.74f, 0.76f, 0.80f },
        { hm_v3(0, 0.26f,  0.86f), 0.42f, 0.045f, 0.68f, 0.70f, 0.74f }
    };
    add_loft_tube(out, tray, 5, 12, true);
    add_ellipsoid(out, hm_v3(0, 0.56f, -0.06f), hm_v3(0.28f, 0.34f, 0.26f), 8, 10, 0.48f, 0.34f, 0.18f, 0);
    add_ellipsoid(out, hm_v3(0, 1.00f,  0.14f), hm_v3(0.22f, 0.22f, 0.23f), 8, 10, 0.56f, 0.74f, 0.24f, 0);
    loft_ring hood[3] = {
        { hm_v3(0, 1.06f,  0.04f), 0.24f, 0.22f, 0.62f, 0.46f, 0.16f },
        { hm_v3(0, 1.18f, -0.18f), 0.16f, 0.15f, 0.62f, 0.46f, 0.16f },
        { hm_v3(0, 1.16f, -0.46f), 0.03f, 0.03f, 0.56f, 0.40f, 0.14f }
    };
    add_loft_tube(out, hood, 3, 8, true);
    loft_ring nose[2] = { { hm_v3(0, 0.98f, 0.34f), 0.045f, 0.045f, 0.56f, 0.74f, 0.24f },
                          { hm_v3(0, 0.94f, 0.58f), 0.010f, 0.010f, 0.50f, 0.68f, 0.20f } };
    add_loft_tube(out, nose, 2, 6, true);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[2] = { { hm_v3(sx * 0.20f, 1.04f, 0.10f), 0.05f, 0.04f, 0.56f, 0.74f, 0.24f },
                             { hm_v3(sx * 0.56f, 1.12f, 0.02f), 0.01f, 0.01f, 0.50f, 0.68f, 0.20f } };
        add_loft_tube(out, ear, 2, 6, true);
        add_ellipsoid(out, hm_v3(sx * 0.08f, 1.04f, 0.34f), hm_v3(0.032f, 0.026f, 0.022f), 5, 6, 1.0f, 0.24f, 0.10f, 1.6f);
        loft_ring arm[2] = { { hm_v3(sx * 0.26f, 0.74f, 0.06f), 0.07f, 0.07f, 0.56f, 0.74f, 0.24f },
                             { hm_v3(sx * 0.36f, 0.26f, 0.58f), 0.06f, 0.06f, 0.52f, 0.68f, 0.22f } };
        add_loft_tube(out, arm, 2, 6, true);
    }
}

static void build_wolf(hm_mesh *out) {
    const float gr = 0.46f, gg = 0.49f, gb = 0.54f, lt = 0.74f;
    const loft_ring body[7] = {
        { hm_v3(0, 0.72f, -0.74f), 0.10f, 0.11f, gr * 0.88f, gg * 0.88f, gb * 0.88f },
        { hm_v3(0, 0.75f, -0.54f), 0.19f, 0.21f, gr, gg, gb },
        { hm_v3(0, 0.70f, -0.22f), 0.16f, 0.18f, gr * 0.96f, gg * 0.96f, gb * 0.96f },
        { hm_v3(0, 0.73f,  0.14f), 0.21f, 0.25f, gr * 1.05f, gg * 1.05f, gb * 1.05f },
        { hm_v3(0, 0.78f,  0.44f), 0.22f, 0.24f, lt * 0.85f, lt * 0.88f, lt * 0.92f },
        { hm_v3(0, 0.86f,  0.64f), 0.15f, 0.17f, gr, gg, gb },
        { hm_v3(0, 0.92f,  0.76f), 0.12f, 0.13f, gr, gg, gb }
    };
    add_loft_tube(out, body, 7, 12, true);
    const loft_ring head[4] = {
        { hm_v3(0, 0.95f, 0.72f), 0.14f, 0.14f, gr, gg, gb },
        { hm_v3(0, 0.94f, 0.88f), 0.11f, 0.10f, gr * 1.05f, gg * 1.05f, gb * 1.05f },
        { hm_v3(0, 0.89f, 1.08f), 0.065f,0.060f,lt * 0.9f, lt * 0.92f, lt * 0.95f },
        { hm_v3(0, 0.88f, 1.18f), 0.032f,0.030f,0.12f, 0.12f, 0.14f }
    };
    add_loft_tube(out, head, 4, 10, true);
    const loft_ring tail[5] = {
        { hm_v3(0, 0.74f, -0.72f), 0.06f, 0.06f, gr, gg, gb },
        { hm_v3(0, 0.70f, -0.94f), 0.10f, 0.10f, gr * 0.9f, gg * 0.9f, gb * 0.92f },
        { hm_v3(0, 0.62f, -1.16f), 0.11f, 0.11f, gr * 0.8f, gg * 0.8f, gb * 0.84f },
        { hm_v3(0, 0.56f, -1.36f), 0.08f, 0.08f, 0.85f, 0.88f, 0.92f },
        { hm_v3(0, 0.54f, -1.48f), 0.02f, 0.02f, 0.90f, 0.92f, 0.96f }
    };
    add_loft_tube(out, tail, 5, 8, true);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[2] = { { hm_v3(sx * 0.09f, 1.04f, 0.78f), 0.042f, 0.038f, gr, gg, gb },
                             { hm_v3(sx * 0.12f, 1.22f, 0.80f), 0.008f, 0.008f, 0.24f, 0.25f, 0.28f } };
        add_loft_tube(out, ear, 2, 6, true);
        add_ellipsoid(out, hm_v3(sx * 0.075f, 0.97f, 0.94f), hm_v3(0.024f, 0.020f, 0.022f), 5, 6, 1.0f, 0.76f, 0.18f, 1.5f);
        loft_ring fl[4] = {
            { hm_v3(sx * 0.16f, 0.68f, 0.36f), 0.085f, 0.095f, gr, gg, gb },
            { hm_v3(sx * 0.17f, 0.42f, 0.48f), 0.058f, 0.062f, gr * 0.92f, gg * 0.92f, gb * 0.94f },
            { hm_v3(sx * 0.17f, 0.18f, 0.62f), 0.042f, 0.044f, lt * 0.9f, lt * 0.92f, lt * 0.95f },
            { hm_v3(sx * 0.17f, 0.04f, 0.68f), 0.055f, 0.040f, 0.84f, 0.86f, 0.90f }
        };
        add_loft_tube(out, fl, 4, 8, true);
        loft_ring hl[4] = {
            { hm_v3(sx * 0.16f, 0.68f, -0.48f), 0.105f, 0.125f, gr, gg, gb },
            { hm_v3(sx * 0.17f, 0.44f, -0.62f), 0.068f, 0.078f, gr * 0.92f, gg * 0.92f, gb * 0.94f },
            { hm_v3(sx * 0.17f, 0.18f, -0.72f), 0.045f, 0.048f, lt * 0.9f, lt * 0.92f, lt * 0.95f },
            { hm_v3(sx * 0.17f, 0.04f, -0.68f), 0.055f, 0.040f, 0.84f, 0.86f, 0.90f }
        };
        add_loft_tube(out, hl, 4, 8, true);
    }
}

static void build_yeti(hm_mesh *out) {
    const float wr = 0.88f, wg = 0.91f, wb = 0.95f, sr = 0.72f, sg = 0.77f, sb = 0.84f;
    const loft_ring torso[6] = {
        { hm_v3(0, 0.68f, -0.06f), 0.34f, 0.30f, sr, sg, sb },
        { hm_v3(0, 0.98f,  0.00f), 0.46f, 0.36f, wr, wg, wb },
        { hm_v3(0, 1.32f,  0.10f), 0.56f, 0.42f, wr, wg, wb },
        { hm_v3(0, 1.62f,  0.22f), 0.50f, 0.38f, wr, wg, wb },
        { hm_v3(0, 1.80f,  0.24f), 0.34f, 0.28f, wr, wg, wb },
        { hm_v3(0, 1.86f,  0.26f), 0.18f, 0.16f, wr, wg, wb }
    };
    add_loft_tube(out, torso, 6, 14, true);
    add_ellipsoid(out, hm_v3(0, 1.78f, 0.38f), hm_v3(0.24f, 0.25f, 0.24f), 8, 12, wr, wg, wb, 0);
    add_ellipsoid(out, hm_v3(0, 1.75f, 0.52f), hm_v3(0.16f, 0.17f, 0.12f), 8, 10, 0.30f, 0.34f, 0.40f, 0);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        add_ellipsoid(out, hm_v3(sx * 0.07f, 1.80f, 0.62f), hm_v3(0.032f, 0.022f, 0.020f), 5, 6, 0.65f, 0.94f, 1.0f, 1.8f);
        loft_ring fang[2] = { { hm_v3(sx * 0.055f, 1.68f, 0.62f), 0.018f, 0.018f, 0.96f, 0.95f, 0.90f },
                              { hm_v3(sx * 0.060f, 1.60f, 0.63f), 0.004f, 0.004f, 0.98f, 0.98f, 0.95f } };
        add_loft_tube(out, fang, 2, 6, true);
        loft_ring leg[4] = {
            { hm_v3(sx * 0.26f, 0.74f, -0.02f), 0.20f, 0.21f, wr, wg, wb },
            { hm_v3(sx * 0.28f, 0.42f,  0.06f), 0.17f, 0.18f, sr, sg, sb },
            { hm_v3(sx * 0.28f, 0.14f,  0.00f), 0.15f, 0.16f, wr, wg, wb },
            { hm_v3(sx * 0.28f, 0.03f,  0.10f), 0.17f, 0.10f, 0.28f, 0.31f, 0.36f }
        };
        add_loft_tube(out, leg, 4, 10, true);
        loft_ring arm[4] = {
            { hm_v3(sx * 0.56f, 1.56f, 0.14f), 0.21f, 0.21f, wr, wg, wb },
            { hm_v3(sx * 0.68f, 1.12f, 0.22f), 0.18f, 0.18f, sr, sg, sb },
            { hm_v3(sx * 0.64f, 0.68f, 0.38f), 0.17f, 0.17f, wr, wg, wb },
            { hm_v3(sx * 0.58f, 0.52f, 0.46f), 0.15f, 0.14f, 0.30f, 0.34f, 0.40f }
        };
        add_loft_tube(out, arm, 4, 10, true);
    }
}

static void build_frost_king(hm_mesh *out) {
    const loft_ring torso[5] = {
        { hm_v3(0, 0.78f, -0.02f), 0.26f, 0.22f, 0.18f, 0.22f, 0.28f },
        { hm_v3(0, 1.10f,  0.00f), 0.34f, 0.25f, 0.22f, 0.28f, 0.36f },
        { hm_v3(0, 1.44f,  0.02f), 0.42f, 0.28f, 0.24f, 0.30f, 0.38f },
        { hm_v3(0, 1.66f,  0.02f), 0.32f, 0.22f, 0.20f, 0.38f, 0.54f },
        { hm_v3(0, 1.76f,  0.02f), 0.16f, 0.15f, 0.72f, 0.86f, 0.94f }
    };
    add_loft_tube(out, torso, 5, 12, true);
    const loft_ring cape[5] = {
        { hm_v3(0, 1.66f, -0.18f), 0.44f, 0.06f, 0.16f, 0.38f, 0.58f },
        { hm_v3(0, 1.32f, -0.28f), 0.52f, 0.06f, 0.14f, 0.34f, 0.54f },
        { hm_v3(0, 0.90f, -0.38f), 0.60f, 0.06f, 0.12f, 0.30f, 0.50f },
        { hm_v3(0, 0.46f, -0.48f), 0.66f, 0.06f, 0.10f, 0.26f, 0.46f },
        { hm_v3(0, 0.12f, -0.56f), 0.70f, 0.05f, 0.12f, 0.30f, 0.52f }
    };
    add_loft_tube(out, cape, 5, 10, true);
    add_ellipsoid(out, hm_v3(0, 1.94f, 0.05f), hm_v3(0.18f, 0.21f, 0.19f), 8, 12, 0.76f, 0.88f, 0.96f, 0.15f);
    add_ellipsoid(out, hm_v3(-0.07f, 1.96f, 0.22f), hm_v3(0.030f, 0.022f, 0.020f), 5, 6, 0.45f, 0.96f, 1.0f, 2.2f);
    add_ellipsoid(out, hm_v3( 0.07f, 1.96f, 0.22f), hm_v3(0.030f, 0.022f, 0.020f), 5, 6, 0.45f, 0.96f, 1.0f, 2.2f);

    const loft_ring band[2] = {
        { hm_v3(0, 2.08f, 0.04f), 0.20f, 0.20f, 0.86f, 0.68f, 0.22f },
        { hm_v3(0, 2.18f, 0.04f), 0.21f, 0.21f, 0.92f, 0.74f, 0.26f }
    };
    add_loft_tube(out, band, 2, 12, false);
    for (int i = 0; i < 8; i++) {
        float a = (float)i * (6.2831853f / 8.0f);
        float sh = (i % 2 == 0) ? 0.26f : 0.16f;
        float sx = sinf(a) * 0.19f, sz = cosf(a) * 0.19f + 0.04f;
        loft_ring sp[2] = { { hm_v3(sx, 2.16f, sz), 0.032f, 0.032f, 0.92f, 0.74f, 0.26f },
                            { hm_v3(sx * 1.12f, 2.16f + sh, sz), 0.005f, 0.005f, 1.0f, 0.86f, 0.40f } };
        add_loft_tube(out, sp, 2, 5, true);
    }
    for (int i = -2; i <= 2; i++) {
        float bx = (float)i * 0.045f, bl = 0.24f - fabsf((float)i) * 0.04f;
        loft_ring ic[2] = { { hm_v3(bx, 1.80f, 0.18f), 0.022f, 0.022f, 0.78f, 0.94f, 1.0f },
                            { hm_v3(bx, 1.80f - bl, 0.19f), 0.004f, 0.004f, 0.90f, 0.98f, 1.0f } };
        add_loft_tube(out, ic, 2, 5, true);
    }
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring leg[3] = {
            { hm_v3(sx * 0.20f, 0.82f, 0.0f), 0.14f, 0.15f, 0.20f, 0.24f, 0.30f },
            { hm_v3(sx * 0.22f, 0.40f, 0.04f), 0.11f, 0.12f, 0.18f, 0.22f, 0.28f },
            { hm_v3(sx * 0.22f, 0.04f, 0.04f), 0.11f, 0.09f, 0.14f, 0.16f, 0.20f }
        };
        add_loft_tube(out, leg, 3, 8, true);
        add_ellipsoid(out, hm_v3(sx * 0.46f, 1.58f, 0.02f), hm_v3(0.18f, 0.14f, 0.18f), 6, 8, 0.82f, 0.65f, 0.24f, 0);
        loft_ring arm[3] = {
            { hm_v3(sx * 0.48f, 1.50f, 0.04f), 0.11f, 0.11f, 0.22f, 0.28f, 0.36f },
            { hm_v3(sx * 0.54f, 1.12f, 0.18f), 0.10f, 0.10f, 0.20f, 0.26f, 0.34f },
            { hm_v3(sx * 0.48f, 0.86f, 0.38f), 0.09f, 0.09f, 0.72f, 0.86f, 0.94f }
        };
        add_loft_tube(out, arm, 3, 8, true);
    }
    loft_ring sword[4] = {
        { hm_v3(0.48f, 0.86f, 0.38f), 0.025f, 0.025f, 0.86f, 0.68f, 0.22f },
        { hm_v3(0.48f, 0.94f, 0.58f), 0.16f,  0.030f, 0.86f, 0.68f, 0.22f },
        { hm_v3(0.48f, 1.28f, 1.48f), 0.055f, 0.020f, 0.55f, 0.90f, 1.00f },
        { hm_v3(0.48f, 1.44f, 1.88f), 0.008f, 0.008f, 0.80f, 0.98f, 1.00f }
    };
    add_loft_tube(out, sword, 4, 6, true);
}

static void build_draugr(hm_mesh *out) {
    /* Frozen Undead Draugr (`draugrBody` in `slopeFoes.ts`): gaunt pale ice-blue skin, frosted grave-clothes, glowing blue eyes, icicles */
    const loft_ring torso[5] = {
        { hm_v3(0, 0.78f, -0.02f), 0.20f, 0.16f, 0.36f, 0.40f, 0.44f },
        { hm_v3(0, 1.08f,  0.00f), 0.26f, 0.19f, 0.46f, 0.52f, 0.56f },
        { hm_v3(0, 1.38f,  0.04f), 0.31f, 0.21f, 0.52f, 0.60f, 0.66f },
        { hm_v3(0, 1.56f,  0.06f), 0.24f, 0.17f, 0.66f, 0.74f, 0.80f },
        { hm_v3(0, 1.66f,  0.08f), 0.13f, 0.13f, 0.82f, 0.93f, 1.00f }
    };
    add_loft_tube(out, torso, 5, 10, true);
    /* Tattered frosted grave-cloak */
    const loft_ring cloak[4] = {
        { hm_v3(0, 1.56f, -0.14f), 0.34f, 0.05f, 0.66f, 0.74f, 0.80f },
        { hm_v3(0, 1.15f, -0.22f), 0.38f, 0.05f, 0.54f, 0.62f, 0.68f },
        { hm_v3(0, 0.70f, -0.28f), 0.40f, 0.04f, 0.44f, 0.50f, 0.56f },
        { hm_v3(0, 0.32f, -0.32f), 0.34f, 0.04f, 0.38f, 0.44f, 0.50f }
    };
    add_loft_tube(out, cloak, 4, 8, true);
    /* Pale frost skull + glowing ice-blue eyes + chin/brow icicles */
    add_ellipsoid(out, hm_v3(0, 1.80f, 0.10f), hm_v3(0.16f, 0.19f, 0.17f), 8, 10, 0.82f, 0.93f, 1.00f, 0.12f);
    add_ellipsoid(out, hm_v3(-0.06f, 1.82f, 0.25f), hm_v3(0.026f, 0.020f, 0.018f), 5, 6, 0.48f, 0.90f, 1.0f, 2.0f);
    add_ellipsoid(out, hm_v3( 0.06f, 1.82f, 0.25f), hm_v3(0.026f, 0.020f, 0.018f), 5, 6, 0.48f, 0.90f, 1.0f, 2.0f);
    for (int i = -1; i <= 1; i++) {
        loft_ring ic[2] = { { hm_v3((float)i * 0.05f, 1.66f, 0.22f), 0.016f, 0.016f, 0.80f, 0.94f, 1.0f },
                            { hm_v3((float)i * 0.05f, 1.50f, 0.23f), 0.004f, 0.004f, 0.92f, 0.98f, 1.0f } };
        add_loft_tube(out, ic, 2, 5, true);
    }
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring leg[3] = {
            { hm_v3(sx * 0.16f, 0.80f, 0.0f), 0.10f, 0.11f, 0.34f, 0.39f, 0.43f },
            { hm_v3(sx * 0.17f, 0.40f, 0.04f), 0.08f, 0.09f, 0.28f, 0.32f, 0.36f },
            { hm_v3(sx * 0.17f, 0.04f, 0.06f), 0.09f, 0.07f, 0.22f, 0.25f, 0.28f }
        };
        add_loft_tube(out, leg, 3, 8, true);
        /* Outstretched shambling zombie arms */
        loft_ring arm[3] = {
            { hm_v3(sx * 0.34f, 1.44f, 0.06f), 0.08f, 0.08f, 0.46f, 0.52f, 0.58f },
            { hm_v3(sx * 0.36f, 1.30f, 0.34f), 0.07f, 0.07f, 0.58f, 0.68f, 0.74f },
            { hm_v3(sx * 0.32f, 1.24f, 0.64f), 0.065f, 0.065f, 0.82f, 0.93f, 1.00f }
        };
        add_loft_tube(out, arm, 3, 8, true);
    }
    /* Frosted iron ancient blade */
    loft_ring sw[3] = {
        { hm_v3(0.32f, 1.24f, 0.64f), 0.02f, 0.03f, 0.40f, 0.44f, 0.48f },
        { hm_v3(0.32f, 1.32f, 1.18f), 0.03f, 0.015f, 0.76f, 0.86f, 0.92f },
        { hm_v3(0.32f, 1.36f, 1.42f), 0.006f, 0.006f, 0.88f, 0.95f, 1.00f }
    };
    add_loft_tube(out, sw, 3, 6, true);
}

void hm_models_build_foe_kind(hm_mesh *out, int kind) {
    memset(out, 0, sizeof(*out));
    switch (kind) {
        case 0: build_orc(out); break;
        case 1: build_goblin_sled(out); break;
        case 2: build_wolf(out); break;
        case 3: build_yeti(out); break;
        case 4: build_frost_king(out); break;
        default: build_draugr(out); break;
    }
}

void hm_models_build_npc(hm_mesh *out) {
    memset(out, 0, sizeof(*out));
    /* Cozy Threewaters villager / Innkeeper / Smith / Hermit / Captive (tinted per NPC in instance buffer) */
    const loft_ring coat[5] = {
        { hm_v3(0, 0.38f, 0.0f), 0.28f, 0.24f, 0.82f, 0.82f, 0.84f },
        { hm_v3(0, 0.78f, 0.0f), 0.24f, 0.20f, 0.92f, 0.92f, 0.94f },
        { hm_v3(0, 1.16f, 0.0f), 0.28f, 0.22f, 1.00f, 1.00f, 1.00f },
        { hm_v3(0, 1.44f, 0.0f), 0.24f, 0.19f, 0.95f, 0.95f, 0.96f },
        { hm_v3(0, 1.54f, 0.0f), 0.12f, 0.12f, 0.85f, 0.76f, 0.68f }
    };
    add_loft_tube(out, coat, 5, 10, true);
    /* Warm head + winter fur cap */
    add_ellipsoid(out, hm_v3(0, 1.68f, 0.02f), hm_v3(0.14f, 0.16f, 0.15f), 8, 10, 0.86f, 0.68f, 0.56f, 0);
    add_ellipsoid(out, hm_v3(0, 1.80f, 0.00f), hm_v3(0.16f, 0.10f, 0.16f), 6, 10, 0.42f, 0.32f, 0.24f, 0);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring leg[2] = { { hm_v3(sx * 0.12f, 0.44f, 0), 0.09f, 0.09f, 0.24f, 0.20f, 0.17f },
                             { hm_v3(sx * 0.12f, 0.04f, 0), 0.08f, 0.09f, 0.18f, 0.14f, 0.11f } };
        add_loft_tube(out, leg, 2, 6, true);
        loft_ring arm[2] = { { hm_v3(sx * 0.30f, 1.38f, 0.0f), 0.08f, 0.08f, 0.90f, 0.90f, 0.92f },
                             { hm_v3(sx * 0.32f, 0.88f, 0.12f), 0.065f, 0.065f, 0.84f, 0.66f, 0.54f } };
        add_loft_tube(out, arm, 2, 6, true);
    }
}
