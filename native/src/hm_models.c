#include "hm_models.h"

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

void hm_mesh_free(hm_mesh *m) {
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

static void add_loft_tube(hm_mesh *m, const loft_ring *rings, int n_rings, int segs, bool cap_ends) {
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
        /* Keep `side` pointing consistently +X when possible */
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
        for (int s = 0; s < segs; s++) {
            int sn = (s + 1) % segs;
            hm_vec3 p00 = pts[i * segs + s],       n00 = nrm[i * segs + s];
            hm_vec3 p01 = pts[i * segs + sn],      n01 = nrm[i * segs + sn];
            hm_vec3 p10 = pts[(i + 1) * segs + s], n10 = nrm[(i + 1) * segs + s];
            hm_vec3 p11 = pts[(i + 1) * segs + sn],n11 = nrm[(i + 1) * segs + sn];
            hm_mesh_vert v00 = { p00.x, p00.y, p00.z, n00.x, n00.y, n00.z, r0->r, r0->g, r0->b, 0.0f };
            hm_mesh_vert v01 = { p01.x, p01.y, p01.z, n01.x, n01.y, n01.z, r0->r, r0->g, r0->b, 0.0f };
            hm_mesh_vert v10 = { p10.x, p10.y, p10.z, n10.x, n10.y, n10.z, r1->r, r1->g, r1->b, 0.0f };
            hm_mesh_vert v11 = { p11.x, p11.y, p11.z, n11.x, n11.y, n11.z, r1->r, r1->g, r1->b, 0.0f };
            m_push(m, v00); m_push(m, v10); m_push(m, v01);
            m_push(m, v01); m_push(m, v10); m_push(m, v11);
        }
    }

    if (cap_ends) {
        hm_vec3 t0 = hm_v3_norm(hm_v3_sub(rings[0].c, rings[1].c));
        hm_vec3 t1 = hm_v3_norm(hm_v3_sub(rings[n_rings - 1].c, rings[n_rings - 2].c));
        for (int s = 0; s < segs; s++) {
            int sn = (s + 1) % segs;
            hm_vec3 a0 = pts[s], b0 = pts[sn], c0 = rings[0].c;
            m_push(m, (hm_mesh_vert){ c0.x, c0.y, c0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
            m_push(m, (hm_mesh_vert){ b0.x, b0.y, b0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });
            m_push(m, (hm_mesh_vert){ a0.x, a0.y, a0.z, t0.x, t0.y, t0.z, rings[0].r, rings[0].g, rings[0].b, 0 });

            int base = (n_rings - 1) * segs;
            hm_vec3 a1 = pts[base + s], b1 = pts[base + sn], c1 = rings[n_rings - 1].c;
            m_push(m, (hm_mesh_vert){ c1.x, c1.y, c1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
            m_push(m, (hm_mesh_vert){ a1.x, a1.y, a1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
            m_push(m, (hm_mesh_vert){ b1.x, b1.y, b1.z, t1.x, t1.y, t1.z, rings[n_rings - 1].r, rings[n_rings - 1].g, rings[n_rings - 1].b, 0 });
        }
    }
    free(pts);
    free(nrm);
}

static void add_ellipsoid(hm_mesh *m, hm_vec3 center, hm_vec3 rad, int stacks, int slices,
                          float r, float g, float b, float emissive) {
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
            for (int k = 0; k < 4; k++) {
                hm_vec3 p = { center.x + d[k].x * rad.x, center.y + d[k].y * rad.y, center.z + d[k].z * rad.z };
                hm_vec3 n = hm_v3_norm((hm_vec3){ d[k].x / fmaxf(rad.x, 1e-3f), d[k].y / fmaxf(rad.y, 1e-3f), d[k].z / fmaxf(rad.z, 1e-3f) });
                v[k] = (hm_mesh_vert){ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, emissive };
            }
            m_push(m, v[0]); m_push(m, v[2]); m_push(m, v[1]);
            m_push(m, v[1]); m_push(m, v[2]); m_push(m, v[3]);
        }
    }
}

/* Sculpted curved alpine ski with upturned rocker tip, camber arch & binding block */
static void add_curved_ski(hm_mesh *m, float x_off, float z_center, float length, float width,
                           float r, float g, float b) {
    const int steps = 16;
    loft_ring rings[17];
    for (int i = 0; i <= steps; i++) {
        float u = (float)i / (float)steps; /* 0 = tail, 1 = upturned tip */
        float z = z_center + (u - 0.5f) * length;
        float tip_up = (u > 0.80f) ? powf((u - 0.80f) / 0.20f, 2.0f) * 0.16f : 0.0f;
        float tail_up = (u < 0.08f) ? powf((0.08f - u) / 0.08f, 2.0f) * 0.04f : 0.0f;
        float y = 0.016f + tip_up + tail_up;
        /* Tapered waist & pointed tip */
        float w_scale = (u > 0.90f) ? (1.0f - (u - 0.90f) / 0.11f) : (0.86f + 0.14f * cosf((u - 0.5f) * 6.0f));
        float cr = (u > 0.78f || u < 0.12f) ? r : r * 0.82f;
        float cg = (u > 0.78f || u < 0.12f) ? g : g * 0.82f;
        float cb = (u > 0.78f || u < 0.12f) ? b : b * 0.82f;
        rings[i] = (loft_ring){ hm_v3(x_off, y, z), width * 0.5f * fmaxf(w_scale, 0.12f), 0.014f, cr, cg, cb };
    }
    add_loft_tube(m, rings, steps + 1, 8, true);
    /* Sleek ski binding */
    add_ellipsoid(m, hm_v3(x_off, 0.055f, z_center - 0.05f), hm_v3(width * 0.48f, 0.038f, 0.18f), 6, 8, 0.14f, 0.15f, 0.18f, 0.0f);
}

/* ---------------- Zero-Dependency Binary GLB Mesh Loader (`figures/superhero-male.glb`) ---------------- */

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

typedef struct { int buffer_view, byte_offset, count, comp_type; } glb_accessor;
typedef struct { int byte_offset, byte_length, byte_stride; } glb_view;

static bool load_glb_human_posed(hm_mesh *out, const char *glb_path, bool mounted_on_horse) {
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

    /* Parse bufferViews array */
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

    /* Parse accessors array */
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

    /* Find every primitive in `meshes` and emit posed triangles */
    const char *mp = find_json_key(json, jend, "meshes");
    if (!mp || *mp != '[') { free(buf); return false; }
    const char *p = mp;
    int tris_loaded = 0;

    while (p < jend) {
        const char *ap = find_json_key(p, jend, "attributes");
        if (!ap || *ap != '{') break;
        const char *ao_end = ap; int d = 0;
        while (ao_end < jend) { if (*ao_end == '{') d++; else if (*ao_end == '}') { d--; ao_end++; if (d == 0) break; continue; } ao_end++; }

        int pos_acc = -1, nrm_acc = -1, idx_acc = -1;
        parse_int_val(find_json_key(ap, ao_end, "POSITION"), ao_end, &pos_acc);
        parse_int_val(find_json_key(ap, ao_end, "NORMAL"),   ao_end, &nrm_acc);
        /* `indices` sits just after `attributes` in the primitive object */
        const char *prim_end = ao_end;
        while (prim_end < jend && *prim_end != '}') prim_end++;
        parse_int_val(find_json_key(ao_end, prim_end, "indices"), prim_end, &idx_acc);
        p = prim_end;

        if (pos_acc < 0 || pos_acc >= acc_count || idx_acc < 0 || idx_acc >= acc_count) continue;
        glb_accessor pa = accs[pos_acc], ia = accs[idx_acc];
        if (pa.buffer_view < 0 || pa.buffer_view >= view_count || ia.buffer_view < 0 || ia.buffer_view >= view_count) continue;

        const uint8_t *p_ptr = bin + views[pa.buffer_view].byte_offset + pa.byte_offset;
        int p_stride = views[pa.buffer_view].byte_stride ? views[pa.buffer_view].byte_stride : 12;
        const uint8_t *n_ptr = NULL;
        int n_stride = 12;
        if (nrm_acc >= 0 && nrm_acc < acc_count && accs[nrm_acc].buffer_view >= 0) {
            n_ptr = bin + views[accs[nrm_acc].buffer_view].byte_offset + accs[nrm_acc].byte_offset;
            n_stride = views[accs[nrm_acc].buffer_view].byte_stride ? views[accs[nrm_acc].buffer_view].byte_stride : 12;
        }
        const uint8_t *i_ptr = bin + views[ia.buffer_view].byte_offset + ia.byte_offset;

        /* Pose each vertex from T-pose into an athletic alpine skiing or horseback-riding posture! */
        hm_mesh_vert *vtmp = (hm_mesh_vert *)malloc((size_t)pa.count * sizeof(hm_mesh_vert));
        if (!vtmp) continue;

        for (int vi = 0; vi < pa.count; vi++) {
            float fp[3], fn[3] = { 0, 1, 0 };
            memcpy(fp, p_ptr + (size_t)vi * (size_t)p_stride, 12);
            if (n_ptr) memcpy(fn, n_ptr + (size_t)vi * (size_t)n_stride, 12);

            float x = fp[0], y = fp[1], z = fp[2];
            float nx = fn[0], ny = fn[1], nz = fn[2];

            /* Outfit coloration by body region (alpine ski boots, ski pants, jacket, gloves, helmet) */
            float cr = 0.14f, cg = 0.42f, cb = 0.72f; /* glacier blue alpine jacket */
            if (y < 0.24f)      { cr = 0.15f; cg = 0.16f; cb = 0.20f; } /* ski boots */
            else if (y < 0.94f) { cr = 0.13f; cg = 0.16f; cb = 0.24f; } /* dark alpine ski pants */
            else if (y > 1.56f) {
                /* Glossy white alpine helmet + dark tinted ski goggles + warm skin lower face */
                if (y > 1.65f && z > 0.04f && y < 1.74f && fabsf(x) < 0.075f) {
                    cr = 0.10f; cg = 0.12f; cb = 0.18f; /* ski goggles */
                } else if (y < 1.66f && z > 0.02f) {
                    cr = 0.82f; cg = 0.64f; cb = 0.54f; /* face */
                } else {
                    cr = 0.92f; cg = 0.94f; cb = 0.97f; /* white ski helmet */
                }
            } else if (fabsf(x) > 0.68f) {
                cr = 0.14f; cg = 0.14f; cb = 0.17f; /* alpine gloves */
            }

            /* 1. Lower T-pose arms (`|x| > 0.19, y in 1.15..1.58`) smoothly down & forward! */
            if (fabsf(x) > 0.19f && y > 1.15f && y < 1.60f) {
                float sgn = x >= 0.0f ? 1.0f : -1.0f;
                float sh_x = sgn * 0.20f, sh_y = 1.44f, sh_z = -0.02f;
                float ax = fabsf(x) - 0.20f; /* distance out from shoulder along T-pose arm */
                float ay = y - sh_y;
                float az = z - sh_z;
                /* Smoothly blend shoulder transition over first 8 cm */
                float w = hm_clampf(ax / 0.10f, 0.0f, 1.0f);
                /* Rotate arm ~62 deg downward and ~38 deg forward around shoulder */
                float ang_dn = (mounted_on_horse ? 0.98f : 1.06f) * w;
                float ang_fw = (mounted_on_horse ? 0.72f : 0.64f) * w;
                /* First drop arm down in XY */
                float rx = ax * cosf(ang_dn) + ay * sinf(ang_dn);
                float ry = -ax * sinf(ang_dn) + ay * cosf(ang_dn);
                /* Then swing arm forward in XZ */
                float fx = rx * cosf(ang_fw) - az * sinf(ang_fw);
                float fz = rx * sinf(ang_fw) + az * cosf(ang_fw);
                /* Bend forearm slightly forward past elbow (ax > 0.30) */
                if (ax > 0.30f) {
                    float ef = hm_clampf((ax - 0.30f) / 0.25f, 0.0f, 1.0f);
                    fz += ef * 0.18f;
                    ry += ef * 0.12f;
                }
                x = sh_x + sgn * fx;
                y = sh_y + ry;
                z = sh_z + fz;
            }

            if (mounted_on_horse) {
                /* 2a. Mounted Rider astride the horse's saddle (saddle top at y ~ 1.48, z ~ -0.04) */
                if (y < 0.96f) {
                    float leg_t = hm_clampf((0.96f - y) / 0.96f, 0.0f, 1.0f);
                    float sgn = x >= 0.0f ? 1.0f : -1.0f;
                    /* Straddle around horse barrel (half-width ~0.30) + bend knees forward into stirrups */
                    x += sgn * (0.21f * sinf(leg_t * 2.1f) + 0.08f * leg_t);
                    float knee = sinf(leg_t * (float)M_PI);
                    z += knee * 0.28f - leg_t * 0.06f;
                    y = 0.96f - leg_t * 0.74f;
                } else {
                    /* Lean rider torso forward into an athletic gallop/ski crouch */
                    float dy = y - 0.96f;
                    z += dy * 0.24f;
                    y = 0.96f + dy * 0.96f;
                }
                /* Seat pelvis cleanly onto the horse's saddle */
                y += 0.52f;
                z -= 0.04f;
            } else {
                /* 2b. Athletic Alpine Skier stance: bent knees, forward shin/torso lean, feet over twin skis */
                if (y < 0.94f) {
                    float t = hm_clampf(y / 0.94f, 0.0f, 1.0f);
                    float knee_fwd = sinf(t * (float)M_PI) * 0.17f;
                    z += knee_fwd;
                    y = y * 0.86f + 0.045f; /* stand cleanly in ski bindings! */
                    /* Widen stance slightly to match twin ski spacing (x = +-0.19) */
                    x += (x >= 0.0f ? 0.055f : -0.055f) * (1.0f - t * 0.5f);
                } else {
                    float dy = y - 0.94f;
                    float lean_ang = 0.28f; /* athletic forward alpine stance */
                    float ny_p = dy * cosf(lean_ang) - z * sinf(lean_ang);
                    float nz_p = dy * sinf(lean_ang) + z * cosf(lean_ang);
                    y = 0.855f + ny_p;
                    z = nz_p;
                }
            }

            vtmp[vi] = (hm_mesh_vert){ x, y, z, nx, ny, nz, cr, cg, cb, 0.0f };
        }

        /* Emit indexed triangles (and recompute crisp smooth normals if needed) */
        for (int ii = 0; ii + 2 < ia.count; ii += 3) {
            uint32_t i0, i1, i2;
            if (ia.comp_type == 5123) { /* UNSIGNED_SHORT */
                uint16_t a, b, c;
                memcpy(&a, i_ptr + (size_t)(ii + 0) * 2, 2);
                memcpy(&b, i_ptr + (size_t)(ii + 1) * 2, 2);
                memcpy(&c, i_ptr + (size_t)(ii + 2) * 2, 2);
                i0 = a; i1 = b; i2 = c;
            } else { /* UNSIGNED_INT */
                memcpy(&i0, i_ptr + (size_t)(ii + 0) * 4, 4);
                memcpy(&i1, i_ptr + (size_t)(ii + 1) * 4, 4);
                memcpy(&i2, i_ptr + (size_t)(ii + 2) * 4, 4);
            }
            if ((int)i0 < pa.count && (int)i1 < pa.count && (int)i2 < pa.count) {
                hm_mesh_vert a = vtmp[i0], b = vtmp[i1], c = vtmp[i2];
                /* Recompute face-aligned normal after pose deformation so lighting stays accurate */
                hm_vec3 ab = hm_v3(b.px - a.px, b.py - a.py, b.pz - a.pz);
                hm_vec3 ac = hm_v3(c.px - a.px, c.py - a.py, c.pz - a.pz);
                hm_vec3 fn = hm_v3_norm(hm_v3_cross(ab, ac));
                a.nx = fn.x; a.ny = fn.y; a.nz = fn.z;
                b.nx = fn.x; b.ny = fn.y; b.nz = fn.z;
                c.nx = fn.x; c.ny = fn.y; c.nz = fn.z;
                m_push(out, a); m_push(out, b); m_push(out, c);
                tris_loaded++;
            }
        }
        free(vtmp);
    }

    free(buf);
    return tris_loaded > 500;
}

/* ---------------- Public Character & Creature Builders ---------------- */

void hm_models_build_skier(hm_mesh *out, const char *glb_path) {
    memset(out, 0, sizeof(*out));
    /* Twin curved alpine skis */
    add_curved_ski(out, -0.19f, 0.05f, 1.88f, 0.11f, 0.86f, 0.16f, 0.14f);
    add_curved_ski(out,  0.19f, 0.05f, 1.88f, 0.11f, 0.86f, 0.16f, 0.14f);

    /* Tapered alpine ski poles with baskets */
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s * 0.42f;
        loft_ring pr[2] = {
            { hm_v3(sx, 0.96f, 0.24f), 0.014f, 0.014f, 0.18f, 0.20f, 0.24f },
            { hm_v3(sx * 1.15f, 0.42f, -0.82f), 0.008f, 0.008f, 0.18f, 0.20f, 0.24f }
        };
        add_loft_tube(out, pr, 2, 6, true);
        add_ellipsoid(out, hm_v3(sx * 1.13f, 0.46f, -0.75f), hm_v3(0.05f, 0.05f, 0.015f), 5, 8, 0.12f, 0.12f, 0.14f, 0.0f);
    }

    if (!load_glb_human_posed(out, glb_path, false)) {
        /* Smooth organic fallback skier if GLB file not found */
        add_ellipsoid(out, hm_v3(0, 1.12f, 0.05f), hm_v3(0.24f, 0.36f, 0.18f), 10, 14, 0.14f, 0.42f, 0.72f, 0);
        add_ellipsoid(out, hm_v3(0, 1.62f, 0.12f), hm_v3(0.14f, 0.15f, 0.15f), 10, 14, 0.93f, 0.94f, 0.97f, 0);
    }
}

void hm_models_build_horse(hm_mesh *out, const char *glb_path, bool with_rider) {
    memset(out, 0, sizeof(*out));

    /* Bay chestnut coat palette matching `src/figures/horseBody.ts` */
    const float br = 0.45f, bg = 0.23f, bb = 0.12f;
    const float dr = 0.18f, dg = 0.10f, db = 0.06f; /* dark points (lower legs, mane, tail) */

    /* 1. Twin long curved alpine skis under the horse's hooves (`SKIS.pair` in `horse.ts`) */
    add_curved_ski(out, -0.22f, 0.06f, 2.45f, 0.15f, 0.84f, 0.18f, 0.14f);
    add_curved_ski(out,  0.22f, 0.06f, 2.45f, 0.15f, 0.84f, 0.18f, 0.14f);

    /* 2. Smooth lofted anatomical horse trunk: buttocks -> croup -> loin -> barrel -> ribcage -> withers -> breast */
    const loft_ring trunk[10] = {
        { hm_v3(0, 1.24f, -0.86f), 0.08f, 0.09f, br * 0.85f, bg * 0.85f, bb * 0.85f },
        { hm_v3(0, 1.29f, -0.76f), 0.22f, 0.22f, br * 0.92f, bg * 0.92f, bb * 0.92f },
        { hm_v3(0, 1.34f, -0.56f), 0.28f, 0.27f, br,         bg,         bb         }, /* muscular croup */
        { hm_v3(0, 1.31f, -0.26f), 0.25f, 0.26f, br,         bg,         bb         }, /* loin */
        { hm_v3(0, 1.23f,  0.02f), 0.28f, 0.32f, br * 1.04f, bg * 1.04f, bb * 1.04f }, /* deep barrel */
        { hm_v3(0, 1.27f,  0.34f), 0.27f, 0.34f, br,         bg,         bb         }, /* ribcage & withers */
        { hm_v3(0, 1.25f,  0.56f), 0.24f, 0.29f, br * 0.96f, bg * 0.96f, bb * 0.96f }, /* shoulders */
        { hm_v3(0, 1.19f,  0.72f), 0.19f, 0.22f, br * 0.92f, bg * 0.92f, bb * 0.92f }, /* breast */
        { hm_v3(0, 1.16f,  0.80f), 0.12f, 0.14f, br * 0.88f, bg * 0.88f, bb * 0.88f },
        { hm_v3(0, 1.16f,  0.84f), 0.04f, 0.05f, br * 0.85f, bg * 0.85f, bb * 0.85f }
    };
    add_loft_tube(out, trunk, 10, 18, true);

    /* Sculpted rounded withers crest & muscular hindquarters caps */
    add_ellipsoid(out, hm_v3(0, 1.47f, 0.38f), hm_v3(0.11f, 0.11f, 0.24f), 8, 12, br, bg, bb, 0);

    /* 3. Smooth arched crested neck from chest/withers up to poll (`horseSculpt.ts` L60) */
    const loft_ring neck[7] = {
        { hm_v3(0, 1.26f, 0.48f), 0.21f, 0.26f, br,         bg,         bb         },
        { hm_v3(0, 1.38f, 0.64f), 0.18f, 0.24f, br,         bg,         bb         },
        { hm_v3(0, 1.54f, 0.80f), 0.15f, 0.21f, br,         bg,         bb         },
        { hm_v3(0, 1.72f, 0.94f), 0.13f, 0.18f, br * 0.98f, bg * 0.98f, bb * 0.98f },
        { hm_v3(0, 1.88f, 1.05f), 0.11f, 0.15f, br * 0.96f, bg * 0.96f, bb * 0.96f },
        { hm_v3(0, 1.99f, 1.12f), 0.10f, 0.13f, br * 0.94f, bg * 0.94f, bb * 0.94f },
        { hm_v3(0, 2.04f, 1.15f), 0.08f, 0.10f, br * 0.92f, bg * 0.92f, bb * 0.92f }
    };
    add_loft_tube(out, neck, 7, 14, true);

    /* 4. Sculpted equine head: poll -> jaw/cheeks -> bridge of nose -> soft dark velvety muzzle */
    const loft_ring head[6] = {
        { hm_v3(0, 2.05f, 1.10f), 0.09f, 0.11f, br,         bg,         bb         }, /* poll */
        { hm_v3(0, 1.98f, 1.20f), 0.12f, 0.15f, br,         bg,         bb         }, /* cheek/jowl */
        { hm_v3(0, 1.89f, 1.35f), 0.09f, 0.11f, br * 0.95f, bg * 0.95f, bb * 0.95f }, /* bridge */
        { hm_v3(0, 1.80f, 1.50f), 0.075f,0.085f,br * 0.80f, bg * 0.80f, bb * 0.80f }, /* nose */
        { hm_v3(0, 1.74f, 1.60f), 0.072f,0.078f,dr * 1.15f, dg * 1.15f, db * 1.15f }, /* velvety muzzle */
        { hm_v3(0, 1.72f, 1.64f), 0.045f,0.050f,dr,         dg,         db         }
    };
    add_loft_tube(out, head, 6, 12, true);

    /* Pointed equine ears & dark glossy eyes */
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        loft_ring ear[3] = {
            { hm_v3(sx * 0.065f, 2.07f, 1.12f), 0.026f, 0.032f, br, bg, bb },
            { hm_v3(sx * 0.085f, 2.18f, 1.14f), 0.020f, 0.024f, br * 0.9f, bg * 0.9f, bb * 0.9f },
            { hm_v3(sx * 0.092f, 2.26f, 1.16f), 0.005f, 0.006f, dr, dg, db }
        };
        add_loft_tube(out, ear, 3, 8, true);
        add_ellipsoid(out, hm_v3(sx * 0.098f, 1.98f, 1.27f), hm_v3(0.022f, 0.022f, 0.026f), 6, 8, 0.05f, 0.04f, 0.04f, 0);
    }

    /* 5. Four Anatomical Articulated Horse Legs (muscular haunch/shoulder -> knee/hock -> slender cannon -> hoof) */
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        /* Foreleg: shoulder -> elbow -> forearm -> knee -> cannon -> fetlock -> pastern -> hoof (on front ski binding) */
        loft_ring fore[8] = {
            { hm_v3(sx * 0.19f, 1.24f, 0.54f), 0.11f,  0.13f,  br,         bg,         bb         }, /* shoulder */
            { hm_v3(sx * 0.21f, 0.98f, 0.56f), 0.082f, 0.095f, br * 0.95f, bg * 0.95f, bb * 0.95f }, /* elbow */
            { hm_v3(sx * 0.21f, 0.74f, 0.62f), 0.062f, 0.068f, br * 0.85f, bg * 0.85f, bb * 0.85f }, /* forearm */
            { hm_v3(sx * 0.21f, 0.52f, 0.65f), 0.052f, 0.054f, dr * 1.4f,  dg * 1.4f,  db * 1.4f  }, /* knee */
            { hm_v3(sx * 0.21f, 0.27f, 0.65f), 0.038f, 0.042f, dr,         dg,         db         }, /* cannon */
            { hm_v3(sx * 0.21f, 0.16f, 0.65f), 0.044f, 0.046f, dr,         dg,         db         }, /* fetlock */
            { hm_v3(sx * 0.21f, 0.08f, 0.70f), 0.048f, 0.052f, 0.10f,      0.09f,      0.08f      }, /* pastern */
            { hm_v3(sx * 0.21f, 0.025f,0.72f), 0.058f, 0.062f, 0.08f,      0.08f,      0.08f      }  /* hoof */
        };
        add_loft_tube(out, fore, 8, 12, true);

        /* Hindleg: muscular haunch -> stifle -> gaskin -> hock -> cannon -> fetlock -> pastern -> hoof */
        loft_ring hind[8] = {
            { hm_v3(sx * 0.19f, 1.24f, -0.56f), 0.135f, 0.17f,  br,         bg,         bb         }, /* haunch */
            { hm_v3(sx * 0.21f, 0.96f, -0.50f), 0.095f, 0.115f, br * 0.96f, bg * 0.96f, bb * 0.96f }, /* stifle */
            { hm_v3(sx * 0.21f, 0.74f, -0.62f), 0.070f, 0.084f, br * 0.85f, bg * 0.85f, bb * 0.85f }, /* gaskin */
            { hm_v3(sx * 0.21f, 0.54f, -0.68f), 0.054f, 0.062f, dr * 1.4f,  dg * 1.4f,  db * 1.4f  }, /* hock */
            { hm_v3(sx * 0.21f, 0.27f, -0.63f), 0.040f, 0.044f, dr,         dg,         db         }, /* cannon */
            { hm_v3(sx * 0.21f, 0.16f, -0.62f), 0.045f, 0.048f, dr,         dg,         db         }, /* fetlock */
            { hm_v3(sx * 0.21f, 0.08f, -0.57f), 0.050f, 0.054f, 0.10f,      0.09f,      0.08f      }, /* pastern */
            { hm_v3(sx * 0.21f, 0.025f,-0.55f), 0.058f, 0.062f, 0.08f,      0.08f,      0.08f      }  /* hoof */
        };
        add_loft_tube(out, hind, 8, 12, true);
    }

    /* 6. Flowing dark mane along neck crest & full streaming tail */
    const loft_ring mane[6] = {
        { hm_v3(0.03f, 2.08f, 1.08f), 0.035f, 0.06f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.05f, 1.94f, 0.94f), 0.045f, 0.09f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.06f, 1.78f, 0.78f), 0.050f, 0.10f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.06f, 1.62f, 0.62f), 0.048f, 0.09f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.05f, 1.50f, 0.46f), 0.040f, 0.07f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0.03f, 1.46f, 0.34f), 0.020f, 0.04f, 0.09f, 0.06f, 0.05f }
    };
    add_loft_tube(out, mane, 6, 8, true);

    const loft_ring tail[6] = {
        { hm_v3(0, 1.40f, -0.80f), 0.055f, 0.055f, 0.09f, 0.06f, 0.05f },
        { hm_v3(0, 1.32f, -0.94f), 0.075f, 0.080f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 1.12f, -1.04f), 0.092f, 0.095f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 0.86f, -1.10f), 0.085f, 0.090f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 0.60f, -1.14f), 0.062f, 0.065f, 0.08f, 0.05f, 0.04f },
        { hm_v3(0, 0.42f, -1.18f), 0.022f, 0.024f, 0.08f, 0.05f, 0.04f }
    };
    add_loft_tube(out, tail, 6, 10, true);

    if (with_rider) {
        /* Saddle blanket + contoured leather saddle */
        add_ellipsoid(out, hm_v3(0, 1.46f, -0.04f), hm_v3(0.32f, 0.12f, 0.36f), 8, 14, 0.56f, 0.14f, 0.14f, 0);
        add_ellipsoid(out, hm_v3(0, 1.54f, -0.05f), hm_v3(0.26f, 0.09f, 0.28f), 8, 14, 0.22f, 0.12f, 0.07f, 0);
        /* Real `.glb` human rider mounted astride the saddle! */
        if (!load_glb_human_posed(out, glb_path, true)) {
            add_ellipsoid(out, hm_v3(0, 1.98f, 0.02f), hm_v3(0.24f, 0.34f, 0.18f), 10, 14, 0.14f, 0.42f, 0.72f, 0);
            add_ellipsoid(out, hm_v3(0, 2.46f, 0.10f), hm_v3(0.14f, 0.15f, 0.15f), 10, 14, 0.93f, 0.94f, 0.97f, 0);
        }
    }
}

void hm_models_build_foe(hm_mesh *out) {
    memset(out, 0, sizeof(*out));
    /* Smooth muscular alpine monster/raider silhouette (tinted & scaled per Orc / Wolf / Yeti / Frost King) */
    const loft_ring torso[5] = {
        { hm_v3(0, 0.78f, -0.04f), 0.26f, 0.22f, 0.72f, 0.72f, 0.75f },
        { hm_v3(0, 1.05f,  0.00f), 0.36f, 0.26f, 0.92f, 0.92f, 0.94f },
        { hm_v3(0, 1.38f,  0.04f), 0.44f, 0.30f, 1.00f, 1.00f, 1.00f }, /* broad hunched chest */
        { hm_v3(0, 1.60f,  0.06f), 0.34f, 0.24f, 0.95f, 0.95f, 0.96f },
        { hm_v3(0, 1.70f,  0.06f), 0.18f, 0.16f, 0.88f, 0.88f, 0.90f }
    };
    add_loft_tube(out, torso, 5, 14, true);

    /* Sculpted head + horned alpine helm/crown */
    add_ellipsoid(out, hm_v3(0, 1.90f, 0.10f), hm_v3(0.22f, 0.24f, 0.23f), 10, 14, 0.98f, 0.98f, 1.00f, 0.0f);
    for (int s = -1; s <= 1; s += 2) {
        float sx = (float)s;
        /* Curved horns */
        loft_ring horn[4] = {
            { hm_v3(sx * 0.16f, 2.02f, 0.08f), 0.055f, 0.055f, 0.85f, 0.80f, 0.65f },
            { hm_v3(sx * 0.30f, 2.16f, 0.12f), 0.042f, 0.042f, 0.92f, 0.88f, 0.74f },
            { hm_v3(sx * 0.38f, 2.34f, 0.18f), 0.025f, 0.025f, 0.98f, 0.95f, 0.85f },
            { hm_v3(sx * 0.35f, 2.48f, 0.24f), 0.008f, 0.008f, 1.00f, 0.98f, 0.92f }
        };
        add_loft_tube(out, horn, 4, 8, true);

        /* Muscular legs */
        loft_ring leg[4] = {
            { hm_v3(sx * 0.22f, 0.86f, 0.00f), 0.15f, 0.16f, 0.78f, 0.78f, 0.80f },
            { hm_v3(sx * 0.24f, 0.48f, 0.06f), 0.12f, 0.13f, 0.72f, 0.72f, 0.75f },
            { hm_v3(sx * 0.24f, 0.14f, 0.00f), 0.10f, 0.11f, 0.55f, 0.55f, 0.58f },
            { hm_v3(sx * 0.24f, 0.02f, 0.08f), 0.12f, 0.08f, 0.45f, 0.45f, 0.48f }
        };
        add_loft_tube(out, leg, 4, 10, true);

        /* Muscular arms + shoulder pauldrons */
        add_ellipsoid(out, hm_v3(sx * 0.48f, 1.50f, 0.04f), hm_v3(0.18f, 0.16f, 0.18f), 8, 10, 0.60f, 0.62f, 0.68f, 0.0f);
        loft_ring arm[4] = {
            { hm_v3(sx * 0.50f, 1.44f, 0.04f), 0.13f, 0.13f, 0.92f, 0.92f, 0.94f },
            { hm_v3(sx * 0.58f, 1.08f, 0.14f), 0.11f, 0.11f, 0.88f, 0.88f, 0.90f },
            { hm_v3(sx * 0.54f, 0.78f, 0.34f), 0.10f, 0.10f, 0.85f, 0.85f, 0.88f },
            { hm_v3(sx * 0.52f, 0.72f, 0.40f), 0.11f, 0.11f, 0.80f, 0.80f, 0.82f }
        };
        add_loft_tube(out, arm, 4, 10, true);
    }

    /* Glowing ember eyes */
    add_ellipsoid(out, hm_v3(-0.08f, 1.92f, 0.30f), hm_v3(0.032f, 0.022f, 0.022f), 5, 6, 1.0f, 0.32f, 0.12f, 1.8f);
    add_ellipsoid(out, hm_v3( 0.08f, 1.92f, 0.30f), hm_v3(0.032f, 0.022f, 0.022f), 5, 6, 1.0f, 0.32f, 0.12f, 1.8f);
}
