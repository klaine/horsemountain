/*
 * Grand Horse Mountain — Windows overlay.
 *
 * The macOS host's AppKit overlay views and `HMUIController` (`platform/macos/hm_macos.m`) carried to a small
 * immediate-mode drawer: everything is laid out each frame in AppKit's points, origin at the bottom left, with the
 * same frames, colours and fonts as there, and drawn as one batch of quads over the finished frame. Text is
 * rasterised by GDI into an atlas the first time each glyph is needed; shapes are shaded by their signed distance
 * (`shaders/hlsl/hm_ui.hlsl`). A button is a rectangle remembered from the last frame and the action it stands for.
 */

#include "hm_win_ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hm_combat.h"
#include "hm_platform.h"
#include "hm_win_render.h"

#define SAFE_RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

#define UI_MAX_VERTS   (6 * 24000)
#define UI_MAX_BUTTONS 96
#define ATLAS_W 2048
#define ATLAS_H 1024
#define MAX_FONTS 40

typedef struct { float x, y, w, h; } rectf;
typedef struct { float r, g, b, a; } rgba;

static rectf R(float x, float y, float w, float h) { rectf r = { x, y, w, h }; return r; }
static rgba C(float r, float g, float b, float a) { rgba c = { r, g, b, a }; return c; }
static rgba W(float white, float a) { rgba c = { white, white, white, a }; return c; }
static rectf inset(rectf r, float d) { return R(r.x + d, r.y + d, r.w - 2.0f * d, r.h - 2.0f * d); }

typedef struct {
    float px, py;
    float lx, ly;
    float r, g, b, a;
    float kind, sx, sy, rad;
    float sw, pad0, pad1, pad2;
} ui_vert;

typedef enum { FACE_SYSTEM = 0, FACE_MONO = 1, FACE_SERIF = 2 } font_face;

/* NSFontWeight: regular, medium, semibold, bold, heavy */
enum { WT_REGULAR = 400, WT_MEDIUM = 500, WT_SEMIBOLD = 600, WT_BOLD = 700, WT_HEAVY = 800 };

typedef struct { float pt; int weight; font_face face; } font_spec;

static font_spec F(float pt, int weight) { font_spec f = { pt, weight, FACE_SYSTEM }; return f; }
static font_spec FM(float pt, int weight) { font_spec f = { pt, weight, FACE_MONO }; return f; }

typedef struct {
    uint32_t cp;
    uint16_t x, y, w, h;  /* atlas cell */
    float bx;             /* pixels from the pen to the cell's left */
    float adv;            /* pixels */
} glyph;

typedef struct {
    int px, weight;
    font_face face;
    HFONT hf, fallback;
    int height, ascent;
    glyph ascii[128];
    bool have_ascii[128];
    glyph *extra;
    int extra_n, extra_cap;
} font;

typedef enum {
    ACT_NONE = 0,
    ACT_MENU,     /* `onMenuAction:` with its tag */
    ACT_RUN,      /* `onSelectRun:` */
    ACT_EQUIP,    /* `onEquipPackItem:` */
    ACT_TOGGLE_MENU, ACT_TOGGLE_PACK, ACT_TOGGLE_MAP
} action_kind;

typedef struct {
    rectf r;          /* points */
    action_kind kind;
    int tag;
} button;

typedef enum { BTN_DEFAULT = 0, BTN_ACTIVE = 1, BTN_PRIMARY = 2, BTN_DANGER = 3 } btn_style;

struct hm_ui {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    hm_game *game;

    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11InputLayout *il;
    ID3D11Buffer *vb, *cb;
    ID3D11BlendState *blend;
    ID3D11RasterizerState *rs;
    ID3D11DepthStencilState *ds;
    ID3D11SamplerState *smp;
    ID3D11Texture2D *atlas_tex;
    ID3D11ShaderResourceView *atlas_srv;

    ui_vert *verts;
    int vcount;

    /* Text */
    HDC hdc;
    HBITMAP dib;
    uint8_t *dib_bits;
    uint8_t *atlas;
    bool atlas_dirty;
    int shelf_x, shelf_y, shelf_h;
    font fonts[MAX_FONTS];
    int font_count;

    /* Frame */
    float W, H, scale;
    float mouse_x, mouse_y;  /* points */

    /* Panels (`HMUIController`) */
    bool menu_visible, pack_visible, map_visible, finish_visible;
    int menu_tab;
    bool finish_sheet_shown;
    bool quit;
    char finish_body[512];

    /* HUD text, rewritten every fourth frame as the macOS host does */
    int hud_counter;
    char hud[1024];
    bool hud_debug;

    button buttons[UI_MAX_BUTTONS];
    int button_count;
    button pressed;
    bool has_pressed;
};

/* ---------------- Fonts and the glyph atlas ---------------- */

static const wchar_t *face_name(font_face f) {
    switch (f) {
        case FACE_MONO:  return L"Consolas";
        case FACE_SERIF: return L"Georgia";
        default:         return L"Segoe UI";
    }
}

static font *get_font(hm_ui *ui, font_spec spec) {
    int px = (int)lroundf(spec.pt * ui->scale);
    if (px < 6) px = 6;
    for (int i = 0; i < ui->font_count; i++) {
        font *f = &ui->fonts[i];
        if (f->px == px && f->weight == spec.weight && f->face == spec.face) return f;
    }
    if (ui->font_count >= MAX_FONTS) return &ui->fonts[0];
    font *f = &ui->fonts[ui->font_count++];
    memset(f, 0, sizeof(*f));
    f->px = px;
    f->weight = spec.weight;
    f->face = spec.face;
    f->hf = CreateFontW(-px, 0, 0, 0, spec.weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                        CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face_name(spec.face));
    SelectObject(ui->hdc, f->hf);
    TEXTMETRICW tm;
    GetTextMetricsW(ui->hdc, &tm);
    f->height = tm.tmHeight;
    f->ascent = tm.tmAscent;
    return f;
}

static void reset_atlas(hm_ui *ui) {
    memset(ui->atlas, 0, (size_t)ATLAS_W * ATLAS_H);
    ui->shelf_x = 1;
    ui->shelf_y = 1;
    ui->shelf_h = 0;
    for (int i = 0; i < ui->font_count; i++) {
        memset(ui->fonts[i].have_ascii, 0, sizeof(ui->fonts[i].have_ascii));
        ui->fonts[i].extra_n = 0;
    }
    ui->atlas_dirty = true;
}

static bool rasterize(hm_ui *ui, font *f, uint32_t cp, glyph *out) {
    wchar_t wc = (wchar_t)(cp < 0x10000u ? cp : '?');
    HFONT use = f->hf;
    SelectObject(ui->hdc, use);
    WORD gi = 0;
    /* A glyph the face lacks (▸ and ★ are not in Segoe UI) is taken from Segoe UI Symbol instead */
    if (GetGlyphIndicesW(ui->hdc, &wc, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS) == 1 && gi == 0xFFFF) {
        if (!f->fallback) {
            f->fallback = CreateFontW(-f->px, 0, 0, 0, f->weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                      CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI Symbol");
        }
        use = f->fallback;
        SelectObject(ui->hdc, use);
    }
    SIZE sz = { 0, 0 };
    GetTextExtentPoint32W(ui->hdc, &wc, 1, &sz);
    int margin = f->px / 4 + 2;
    int cw = sz.cx + 2 * margin;
    int ch = f->height;
    if (cw > 256) cw = 256;
    if (ch > 256) ch = 256;
    if (ui->shelf_x + cw + 1 > ATLAS_W) {
        ui->shelf_x = 1;
        ui->shelf_y += ui->shelf_h + 1;
        ui->shelf_h = 0;
    }
    if (ui->shelf_y + ch + 1 > ATLAS_H) return false;

    /* White on black in a 32-bit DIB; with grey anti-aliasing every channel is the coverage */
    for (int y = 0; y < ch; y++) memset(ui->dib_bits + (size_t)y * 256 * 4, 0, (size_t)cw * 4);
    SetTextColor(ui->hdc, RGB(255, 255, 255));
    SetBkMode(ui->hdc, TRANSPARENT);
    TextOutW(ui->hdc, margin, 0, &wc, 1);
    GdiFlush();
    for (int y = 0; y < ch; y++) {
        uint8_t *dst = ui->atlas + (size_t)(ui->shelf_y + y) * ATLAS_W + ui->shelf_x;
        const uint8_t *src = ui->dib_bits + (size_t)y * 256 * 4;
        for (int x = 0; x < cw; x++) dst[x] = src[x * 4 + 1];
    }
    out->cp = cp;
    out->x = (uint16_t)ui->shelf_x;
    out->y = (uint16_t)ui->shelf_y;
    out->w = (uint16_t)cw;
    out->h = (uint16_t)ch;
    out->bx = (float)-margin;
    out->adv = (float)sz.cx;
    ui->shelf_x += cw + 1;
    if (ch > ui->shelf_h) ui->shelf_h = ch;
    ui->atlas_dirty = true;
    return true;
}

static const glyph *get_glyph(hm_ui *ui, font *f, uint32_t cp) {
    if (cp < 128) {
        if (f->have_ascii[cp]) return &f->ascii[cp];
        if (!rasterize(ui, f, cp, &f->ascii[cp])) {
            reset_atlas(ui);
            if (!rasterize(ui, f, cp, &f->ascii[cp])) return NULL;
        }
        f->have_ascii[cp] = true;
        return &f->ascii[cp];
    }
    for (int i = 0; i < f->extra_n; i++) if (f->extra[i].cp == cp) return &f->extra[i];
    if (f->extra_n >= f->extra_cap) {
        int cap = f->extra_cap ? f->extra_cap * 2 : 16;
        glyph *g = (glyph *)realloc(f->extra, (size_t)cap * sizeof(glyph));
        if (!g) return NULL;
        f->extra = g;
        f->extra_cap = cap;
    }
    glyph *g = &f->extra[f->extra_n];
    if (!rasterize(ui, f, cp, g)) {
        reset_atlas(ui);
        g = &f->extra[0];
        if (!rasterize(ui, f, cp, g)) return NULL;
    }
    f->extra_n++;
    return g;
}

/* Next code point of a UTF-8 string (the game's labels and the overlay's own text are UTF-8). */
static uint32_t utf8_next(const char **s) {
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = p[0];
    int n = 1;
    if (c >= 0xF0 && p[1] && p[2] && p[3]) { c = ((c & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu); n = 4; }
    else if (c >= 0xE0 && p[1] && p[2])    { c = ((c & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu); n = 3; }
    else if (c >= 0xC0 && p[1])            { c = ((c & 0x1Fu) << 6) | (p[1] & 0x3Fu); n = 2; }
    *s += n;
    return c;
}

/* ---------------- Drawing (points, origin bottom left, converted to pixels here) ---------------- */

static void push(hm_ui *ui, float px, float py, float lx, float ly, rgba c, float kind, float sx, float sy, float rad, float sw) {
    if (ui->vcount >= UI_MAX_VERTS) return;
    ui_vert *v = &ui->verts[ui->vcount++];
    v->px = px; v->py = py; v->lx = lx; v->ly = ly;
    v->r = c.r; v->g = c.g; v->b = c.b; v->a = c.a;
    v->kind = kind; v->sx = sx; v->sy = sy; v->rad = rad;
    v->sw = sw; v->pad0 = v->pad1 = v->pad2 = 0.0f;
}

/* A quad given by its four pixel corners (top-left, top-right, bottom-right, bottom-left) and their local coords. */
static void push_quad(hm_ui *ui, const float p[4][2], const float l[4][2], rgba c, float kind, float sx, float sy, float rad, float sw) {
    if (ui->vcount + 6 > UI_MAX_VERTS) return;
    static const int order[6] = { 0, 1, 2, 0, 2, 3 };
    for (int i = 0; i < 6; i++) {
        int k = order[i];
        push(ui, p[k][0], p[k][1], l[k][0], l[k][1], c, kind, sx, sy, rad, sw);
    }
}

static float to_px_x(hm_ui *ui, float x) { return x * ui->scale; }
static float to_px_y(hm_ui *ui, float y) { return (ui->H - y) * ui->scale; }

static void shape_box(hm_ui *ui, rectf r, float radius, float stroke, rgba c, float kind) {
    if (c.a <= 0.0f || r.w <= 0.0f || r.h <= 0.0f) return;
    float s = ui->scale;
    float cx = to_px_x(ui, r.x + r.w * 0.5f), cy = to_px_y(ui, r.y + r.h * 0.5f);
    float hw = r.w * 0.5f * s, hh = r.h * 0.5f * s;
    float rad = fminf(radius * s, fminf(hw, hh));
    float sw = stroke * s;
    float m = 1.5f + sw * 0.5f;
    float p[4][2] = { { cx - hw - m, cy - hh - m }, { cx + hw + m, cy - hh - m }, { cx + hw + m, cy + hh + m }, { cx - hw - m, cy + hh + m } };
    float l[4][2] = { { -hw - m, -hh - m }, { hw + m, -hh - m }, { hw + m, hh + m }, { -hw - m, hh + m } };
    push_quad(ui, p, l, c, kind, hw, hh, rad, sw);
}

static void fill_rect(hm_ui *ui, rectf r, rgba c)                    { shape_box(ui, r, 0.0f, 0.0f, c, 2.0f); }
static void fill_rrect(hm_ui *ui, rectf r, float rad, rgba c)        { shape_box(ui, r, rad, 0.0f, c, 2.0f); }
static void stroke_rrect(hm_ui *ui, rectf r, float rad, float w, rgba c) { shape_box(ui, r, rad, w, c, 2.0f); }
static void fill_oval(hm_ui *ui, rectf r, rgba c)                    { shape_box(ui, r, 0.0f, 0.0f, c, 4.0f); }
static void stroke_oval(hm_ui *ui, rectf r, float w, rgba c)         { shape_box(ui, r, 0.0f, w, c, 4.0f); }

static void line(hm_ui *ui, float x0, float y0, float x1, float y1, float width, rgba c) {
    float ax = to_px_x(ui, x0), ay = to_px_y(ui, y0), bx = to_px_x(ui, x1), by = to_px_y(ui, y1);
    float dx = bx - ax, dy = by - ay;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-3f) return;
    dx /= len; dy /= len;
    float nx = -dy, ny = dx;
    float hw = width * ui->scale * 0.5f;
    float m = 1.5f;
    float e = hw + m;
    float p[4][2] = {
        { ax - dx * m + nx * e, ay - dy * m + ny * e }, { bx + dx * m + nx * e, by + dy * m + ny * e },
        { bx + dx * m - nx * e, by + dy * m - ny * e }, { ax - dx * m - nx * e, ay - dy * m - ny * e }
    };
    float l[4][2] = { { -m, e }, { len + m, e }, { len + m, -e }, { -m, -e } };
    push_quad(ui, p, l, c, 3.0f, len, hw, 0.0f, 0.0f);
}

static float line_height(hm_ui *ui, font_spec fs) {
    return (float)get_font(ui, fs)->height / ui->scale;
}

static float text_width(hm_ui *ui, const char *s, font_spec fs) {
    font *f = get_font(ui, fs);
    float w = 0.0f;
    while (*s && *s != '\n') {
        uint32_t cp = utf8_next(&s);
        const glyph *g = get_glyph(ui, f, cp);
        if (g) w += g->adv;
    }
    return w / ui->scale;
}

/* AppKit's `drawAtPoint:` in an unflipped view: `(x, y)` is the bottom left of the line's box. One line. */
static float draw_text(hm_ui *ui, float x, float y, const char *s, font_spec fs, rgba c) {
    font *f = get_font(ui, fs);
    float pen = roundf(to_px_x(ui, x));
    float top = roundf(to_px_y(ui, y) - (float)f->height);
    float start = pen;
    while (*s && *s != '\n') {
        uint32_t cp = utf8_next(&s);
        const glyph *g = get_glyph(ui, f, cp);
        if (!g) continue;
        if (cp != ' ') {
            float x0 = pen + g->bx, y0 = top, x1 = x0 + g->w, y1 = y0 + g->h;
            float p[4][2] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
            float l[4][2] = { { g->x, g->y }, { (float)(g->x + g->w), g->y }, { (float)(g->x + g->w), (float)(g->y + g->h) }, { g->x, (float)(g->y + g->h) } };
            push_quad(ui, p, l, c, 1.0f, 0, 0, 0, 0);
        }
        pen += g->adv;
    }
    return (pen - start) / ui->scale;
}

typedef enum { ALIGN_LEFT, ALIGN_CENTER } text_align;

/* The text of a non-editable `NSTextField`: lines from the top of its frame, 2 pt in, wrapped at words when
 * asked, each left-aligned or centred. */
static void label(hm_ui *ui, rectf fr, const char *text, font_spec fs, rgba c, text_align align, bool wrap) {
    float lh = line_height(ui, fs);
    float y = fr.y + fr.h - 1.0f - lh;
    float maxw = fr.w - 4.0f;
    char buf[512];
    const char *s = text;
    while (*s && y > fr.y - lh * 0.5f) {
        const char *end = s;
        while (*end && *end != '\n') end++;
        size_t n = (size_t)(end - s);
        if (n >= sizeof(buf)) n = sizeof(buf) - 1;
        memcpy(buf, s, n);
        buf[n] = 0;
        const char *next = (*end == '\n') ? end + 1 : end;
        if (wrap && text_width(ui, buf, fs) > maxw) {
            /* Break at the last space that fits */
            size_t cut = 0;
            for (size_t i = 1; i < n; i++) {
                if (buf[i] != ' ') continue;
                char save = buf[i];
                buf[i] = 0;
                bool fits = text_width(ui, buf, fs) <= maxw;
                buf[i] = save;
                if (fits) cut = i; else break;
            }
            if (cut > 0) {
                buf[cut] = 0;
                next = s + cut + 1;
            }
        }
        float tw = text_width(ui, buf, fs);
        float x = (align == ALIGN_CENTER) ? fr.x + (fr.w - tw) * 0.5f : fr.x + 2.0f;
        draw_text(ui, x, y, buf, fs, c);
        y -= lh;
        s = next;
    }
}

/* A label with its own background (`drawsBackground`, a layer's corner radius); its text wraps, as a text
 * field made with `initWithFrame:` wraps. */
static void card(hm_ui *ui, rectf fr, const char *text, font_spec fs, rgba fg, rgba bg, float radius, text_align align) {
    fill_rrect(ui, fr, radius, bg);
    label(ui, fr, text, fs, fg, align, true);
}

/* ---------------- Buttons (`makeStyledButtonEx`) ---------------- */

static bool point_in(rectf r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

static void styled_button(hm_ui *ui, rectf fr, const char *title, action_kind kind, int tag, btn_style style) {
    rgba bg, border, text;
    if (style == BTN_ACTIVE) {
        bg = C(0.17f, 0.32f, 0.52f, 0.96f); border = C(0.98f, 0.86f, 0.46f, 0.82f); text = C(1.00f, 0.95f, 0.74f, 1.0f);
    } else if (style == BTN_PRIMARY) {
        bg = C(0.15f, 0.42f, 0.36f, 0.96f); border = C(0.50f, 0.95f, 0.82f, 0.65f); text = W(0.99f, 1.0f);
    } else if (style == BTN_DANGER) {
        bg = C(0.48f, 0.16f, 0.19f, 0.96f); border = C(1.00f, 0.52f, 0.52f, 0.58f); text = W(0.99f, 1.0f);
    } else {
        bg = C(0.14f, 0.22f, 0.34f, 0.95f); border = C(0.58f, 0.78f, 1.00f, 0.38f); text = W(0.97f, 1.0f);
    }
    /* `NSButtonTypeMomentaryPushIn`: darker while held down */
    if (ui->has_pressed && ui->pressed.kind == kind && ui->pressed.tag == tag && point_in(fr, ui->mouse_x, ui->mouse_y)) {
        bg.r *= 0.72f; bg.g *= 0.72f; bg.b *= 0.72f;
    }
    fill_rrect(ui, fr, 7.0f, bg);
    /* A layer's border lies inside its bounds */
    stroke_rrect(ui, inset(fr, 0.575f), 6.4f, 1.15f, border);

    font_spec fs = F(12.5f, WT_SEMIBOLD);
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", title);
    float maxw = fr.w - 10.0f;
    if (text_width(ui, buf, fs) > maxw) {
        /* `NSLineBreakByTruncatingTail` */
        size_t n = strlen(buf);
        while (n > 0) {
            n--;
            while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80) n--;
            buf[n] = 0;
            char t[260];
            snprintf(t, sizeof(t), "%s\xE2\x80\xA6", buf);
            if (text_width(ui, t, fs) <= maxw) { snprintf(buf, sizeof(buf), "%s", t); break; }
        }
    }
    float tw = text_width(ui, buf, fs);
    float lh = line_height(ui, fs);
    draw_text(ui, fr.x + (fr.w - tw) * 0.5f, fr.y + (fr.h - lh) * 0.5f, buf, fs, text);
    if (ui->button_count < UI_MAX_BUTTONS) {
        button *b = &ui->buttons[ui->button_count++];
        b->r = fr;
        b->kind = kind;
        b->tag = tag;
    }
}

/* ---------------- Panels (`HMUIController`) ---------------- */

static void hide_all_overlays(hm_ui *ui) {
    ui->menu_visible = ui->pack_visible = ui->map_visible = ui->finish_visible = false;
    ui->game->paused = false;
}

void hm_ui_toggle_menu(hm_ui *ui) {
    bool show = !ui->menu_visible;
    hide_all_overlays(ui);
    if (show) {
        ui->menu_visible = true;
        ui->game->paused = true;
    }
}

void hm_ui_toggle_pack(hm_ui *ui) {
    bool show = !ui->pack_visible;
    hide_all_overlays(ui);
    if (show) {
        ui->pack_visible = true;
        ui->game->paused = true;
    }
}

void hm_ui_toggle_map(hm_ui *ui) {
    bool show = !ui->map_visible;
    hide_all_overlays(ui);
    if (show) {
        ui->map_visible = true;
        ui->game->paused = true;
    }
}

bool hm_ui_quit_requested(const hm_ui *ui) { return ui->quit; }

static void show_finish_summary(hm_ui *ui) {
    hm_game *g = ui->game;
    const hm_run *r = &g->slice.runs[g->active_run];
    float gold_t = 0.0f;
    hm_score_medal_times(r, &gold_t, NULL, NULL);
    const char *mName = g->score.last_medal == 3 ? "GOLD MEDAL" : (g->score.last_medal == 2 ? "SILVER MEDAL" : (g->score.last_medal == 1 ? "BRONZE MEDAL" : "RUN FINISHED"));
    snprintf(ui->finish_body, sizeof(ui->finish_body),
             "%s\n\nPiste: %s\nTime: %.2f s  (Gold Target: %.0f s)\nScore: %d   \xC2\xB7   Gates: %d / %d   \xC2\xB7   Tricks Landed: %d\nGold Purse: %d   \xC2\xB7   Crown Shards: %d / 3   \xC2\xB7   Foes Slain: %d",
             mName, hm_run_label(r), g->score.run_time, gold_t,
             g->score.score, g->score.gates_hit, g->score.gates_total, g->score.tricks_landed,
             g->score.gold, g->score.shards, g->score.foes_slain);
    ui->finish_visible = true;
}

static void on_menu_action(hm_ui *ui, int tag) {
    hm_game *g = ui->game;
    switch (tag) {
        case 1: hide_all_overlays(ui); break;
        case 2: hm_game_toggle_demo(g); hide_all_overlays(ui); break;
        case 3: hm_game_cycle_rider(g); break;
        case 4: hm_game_cycle_weather(g); break;
        case 5: hm_game_toggle_orcs(g); break;
        case 6: g->daily_dungeon = !g->daily_dungeon; break;
        case 7: g->tricks_by_hand = !g->tricks_by_hand; break;
        case 8: g->slow_mo_jumps = !g->slow_mo_jumps; break;
        case 9: g->bloom_on = !g->bloom_on; break;
        case 10: g->ultra_materials = !g->ultra_materials; break;
        case 25: hm_game_cycle_wildness(g); break;
        case 26: g->off_piste_on = !g->off_piste_on; break;
        case 11: hm_game_goto_village(g); hide_all_overlays(ui); break;
        case 12: hm_game_enter_deeps(g); hide_all_overlays(ui); break;
        case 13: hm_game_trigger_raid(g); hide_all_overlays(ui); break;
        case 14: hm_game_reset_run(g, g->active_run); hide_all_overlays(ui); break;
        case 15: hm_game_reset_run(g, g->active_run + 1); hide_all_overlays(ui); break;
        case 16: hm_ui_toggle_pack(ui); break;
        case 17: hm_ui_toggle_map(ui); break;
        case 18: hm_combat_toggle_aim_mode(&g->combat); break;
        case 19:
            if (g->peers.role == HM_PEER_OFF) hm_peers_host(&g->peers, HM_PEER_PORT, "HostRider");
            else if (g->peers.role == HM_PEER_HOST) hm_peers_join(&g->peers, "127.0.0.1", HM_PEER_PORT, "GuestRider");
            else hm_peers_stop(&g->peers);
            break;
        case 20: hm_game_trigger_return(g, 1); hide_all_overlays(ui); break; /* Ice ski-jump tower */
        case 21: hm_game_trigger_return(g, 2); hide_all_overlays(ui); break; /* Whirlwind + parachute */
        case 22: hm_game_trigger_return(g, 3); hide_all_overlays(ui); break; /* World-inversion fold */
        case 23: hm_game_trigger_return(g, 4); hide_all_overlays(ui); break; /* Uphill rocket sled */
        case 24: hm_game_trigger_return(g, 0); hide_all_overlays(ui); break; /* Cycle all 7 summit returns */
        case 100: ui->menu_tab = 0; break; /* Tab: Play & Pistes */
        case 101: ui->menu_tab = 1; break; /* Tab: Graphics & Controls */
        case 200: hm_game_set_aa_mode(g, HM_AA_MSAA4); break;
        case 201: hm_game_set_aa_mode(g, HM_AA_MSAA2); break;
        case 202: hm_game_set_aa_mode(g, HM_AA_FXAA); break;
        case 203: hm_game_set_aa_mode(g, HM_AA_TAA); break;
        case 204: hm_game_set_aa_mode(g, HM_AA_OFF); break;
        case 210: hm_game_set_tonemap_mode(g, HM_TONE_ACES); break;
        case 211: hm_game_set_tonemap_mode(g, HM_TONE_AGX); break;
        case 212: hm_game_set_tonemap_mode(g, HM_TONE_NEUTRAL); break;
        case 220: g->shadows_on = !g->shadows_on; break;
        case 230: case 231: case 232: case 233: case 234: case 235: case 236:
            hm_game_set_lod_preset(g, tag - 230);
            break;
        case 240: g->mouse_steer = !g->mouse_steer; break;
        case 241:
            g->cam_mode = (hm_cam_mode)((g->cam_mode + 1) % HM_CAM_COUNT);
            g->cam_placed = false;
            break;
        case 242: g->hud_on = !g->hud_on; break;
        case 243: g->steer_guide_on = !g->steer_guide_on; break;
        case 99: ui->quit = true; break;
        default: break;
    }
}

static void run_action(hm_ui *ui, const button *b) {
    hm_game *g = ui->game;
    switch (b->kind) {
        case ACT_MENU: on_menu_action(ui, b->tag); break;
        case ACT_RUN: hm_game_reset_run(g, b->tag); hide_all_overlays(ui); break;
        case ACT_EQUIP: hm_combat_equip_item(&g->combat, b->tag); break;
        case ACT_TOGGLE_MENU: hm_ui_toggle_menu(ui); break;
        case ACT_TOGGLE_PACK: hm_ui_toggle_pack(ui); break;
        case ACT_TOGGLE_MAP: hm_ui_toggle_map(ui); break;
        default: break;
    }
}

static void section(hm_ui *ui, float x, float y, float w, const char *t) {
    label(ui, R(x, y, w, 18), t, F(11.0f, WT_BOLD), C(0.65f, 0.84f, 1.0f, 0.92f), ALIGN_LEFT, false);
}

static void panel_frame(hm_ui *ui, rectf p, rgba bg, rgba border, float bw) {
    fill_rrect(ui, p, 14.0f, bg);
    stroke_rrect(ui, inset(p, bw * 0.5f), 14.0f - bw * 0.5f, bw, border);
}

/* `rebuildMenuPanel` */
static void draw_menu(hm_ui *ui) {
    hm_game *g = ui->game;
    const float w = 620, h = 510;
    rectf p = R(floorf((ui->W - w) * 0.5f), floorf((ui->H - h) * 0.5f), w, h);
    panel_frame(ui, p, C(0.06f, 0.10f, 0.17f, 0.95f), C(0.62f, 0.82f, 1.0f, 0.35f), 1.4f);
    float ox = p.x, oy = p.y;
#define AT(x, y, ww, hh) R(ox + (x), oy + (y), (ww), (hh))

    label(ui, AT(24, h - 44, 340, 26), "GRAND HORSE MOUNTAIN", F(17.5f, WT_BOLD), C(1.0f, 0.90f, 0.55f, 1.0f), ALIGN_LEFT, false);
    /* Top-right two-tab selector: [Play & Pistes] | [Graphics & AA] */
    styled_button(ui, AT(330, h - 46, 128, 28), "Play & Pistes", ACT_MENU, 100, ui->menu_tab == 0 ? BTN_ACTIVE : BTN_DEFAULT);
    styled_button(ui, AT(464, h - 46, 132, 28), "Graphics & AA", ACT_MENU, 101, ui->menu_tab == 1 ? BTN_ACTIVE : BTN_DEFAULT);

    char t[256];
    if (ui->menu_tab == 0) {
        section(ui, ox + 24, oy + h - 72, 286, "ALPINE PISTES");
        section(ui, ox + 330, oy + h - 72, 266, "MODE, TRICKS & WORLD");

        /* Left column: every piste (the active one highlighted) */
        for (int i = 0; i < g->slice.run_count && i < 8; i++) {
            const hm_run *r = &g->slice.runs[i];
            float gt = 0.0f;
            hm_score_medal_times(r, &gt, NULL, NULL);
            int m = g->score.best_runs[i].best_medal;
            const char *mTag = m == 3 ? " [G]" : (m == 2 ? " [S]" : (m == 1 ? " [B]" : ""));
            snprintf(t, sizeof(t), "%s%d. %s (Gold %.0fs)%s", (i == g->active_run) ? "\xE2\x96\xB8 " : "", i + 1, hm_run_label(r), gt, mTag);
            styled_button(ui, AT(24, h - 114 - (float)i * 42, 286, 35), t, ACT_RUN, i, (i == g->active_run) ? BTN_ACTIVE : BTN_DEFAULT);
        }

        /* Quick controls hint card beneath the left column */
        card(ui, AT(24, 72, 286, 66),
             g->tricks_by_hand
                 ? " By-Hand Controls:\n Mouse or WASD = Carve/Tuck \xC2\xB7 LClick/Shift = Brake\n RClick/X = 180 Switch \xC2\xB7 Z/Space = Skate \xC2\xB7 C = Cam\n Dungeon: WASD Screen-Move \xC2\xB7 C = Dodge \xC2\xB7 Click = Act"
                 : " Browser-Aligned Controls (Auto-Tricks ON):\n Mouse or WASD = Carve/Tuck \xC2\xB7 LClick/Shift = Brake\n RClick/X = 180 Switch \xC2\xB7 Z/Space = Skate \xC2\xB7 C = Cam\n Dungeon: WASD Screen-Move \xC2\xB7 C = Dodge \xC2\xB7 Click = Act",
             F(10.5f, WT_MEDIUM), C(0.82f, 0.90f, 0.98f, 0.95f), C(0.08f, 0.13f, 0.22f, 0.85f), 7.0f, ALIGN_LEFT);

        /* Right column: mode, tricks, off-piste, combat aim, multiplayer + graphics shortcut */
        char labels[12][128];
        snprintf(labels[0], 128, "Watch Demo Pilot: %s", g->demo_mode ? "ON" : "OFF");
        snprintf(labels[1], 128, "Mount: %s", hm_game_rider_name(g->rider_kind));
        snprintf(labels[2], 128, "Weather: %s", hm_game_weather_name(g->weather));
        snprintf(labels[3], 128, "Tricks: %s", g->tricks_by_hand ? "By Hand (1.5x)" : "Done For You");
        snprintf(labels[4], 128, "Trick Style: %s", hm_game_wildness_name(g->trick_wildness));
        snprintf(labels[5], 128, "Off-Piste: %s", g->off_piste_on ? "Allowed" : "Kept In-Piste");
        snprintf(labels[6], 128, "Slow-Mo Jumps: %s", g->slow_mo_jumps ? "ON" : "OFF");
        snprintf(labels[7], 128, "Orc Hunt RPG: %s", g->combat.enabled ? "ON" : "OFF");
        snprintf(labels[8], 128, "Aiming: %s  [F]", g->combat.free_aim ? "Free Hand" : "Auto-Lock");
        snprintf(labels[9], 128, "Peers: %s", g->peers.status);
        snprintf(labels[10], 128, "Daily Seeded Cave: %s", g->daily_dungeon ? "ON" : "OFF");
        snprintf(labels[11], 128, "Graphics: %s \xC2\xB7 %s  \xE2\x86\x92", hm_game_aa_name(g->aa_mode), hm_game_tonemap_name(g->tonemap_mode));
        static const int tags[12] = { 2, 3, 4, 7, 25, 26, 8, 5, 18, 19, 6, 101 };
        bool isOn[12] = {
            g->demo_mode, false, g->weather != HM_WX_CLEAR, g->tricks_by_hand, false,
            g->off_piste_on, g->slow_mo_jumps, g->combat.enabled, g->combat.free_aim,
            g->peers.role != HM_PEER_OFF, g->daily_dungeon, true
        };
        for (int i = 0; i < 12; i++) {
            btn_style st = (i == 11) ? BTN_PRIMARY : (isOn[i] ? BTN_ACTIVE : BTN_DEFAULT);
            styled_button(ui, AT(330, h - 104 - (float)i * 30, 266, 26), labels[i], ACT_MENU, tags[i], st);
        }
    } else {
        /* Tab 1: graphics (4x MSAA / 2x MSAA / FXAA / TAA / off, tone mapping, LOD, controls) */
        section(ui, ox + 24, oy + h - 72, 286, "ANTI-ALIASING (LIVE DIRECT3D PIPELINE)");
        static const char *aaLabels[5] = {
            "4x MSAA  (Hardware Multisampling)",
            "2x MSAA  (Fast Hardware MSAA)",
            "FXAA 3.11  (Post-Process Edge AA)",
            "TAA  (Halton Jitter + Temporal)",
            "Off  (1x Native \xC2\xB7 No AA)"
        };
        for (int i = 0; i < 5; i++) {
            snprintf(t, sizeof(t), "%s%s", ((int)g->aa_mode == i) ? "\xE2\x96\xB8 " : "", aaLabels[i]);
            styled_button(ui, AT(24, h - 108 - (float)i * 32, 286, 28), t, ACT_MENU, 200 + i, ((int)g->aa_mode == i) ? BTN_ACTIVE : BTN_DEFAULT);
        }
        section(ui, ox + 24, oy + h - 280, 286, "TONE MAPPING & LIGHTING");
        static const char *tmLabels[3] = { "ACES Filmic", "AgX", "Neutral" };
        for (int i = 0; i < 3; i++) {
            styled_button(ui, AT(24 + (float)i * 97, h - 314, 92, 28), tmLabels[i], ACT_MENU, 210 + i,
                          ((int)g->tonemap_mode == i) ? BTN_ACTIVE : BTN_DEFAULT);
        }
        snprintf(t, sizeof(t), "Sun Shadows: %s", g->shadows_on ? "ON" : "OFF");
        styled_button(ui, AT(24, h - 352, 140, 28), t, ACT_MENU, 220, g->shadows_on ? BTN_ACTIVE : BTN_DEFAULT);
        snprintf(t, sizeof(t), "HDR Bloom: %s", g->bloom_on ? "ON" : "OFF");
        styled_button(ui, AT(170, h - 352, 140, 28), t, ACT_MENU, 9, g->bloom_on ? BTN_ACTIVE : BTN_DEFAULT);
        snprintf(t, sizeof(t), "Ultra+ Snow/Rock Materials: %s", g->ultra_materials ? "ON" : "OFF");
        styled_button(ui, AT(24, h - 388, 286, 28), t, ACT_MENU, 10, g->ultra_materials ? BTN_ACTIVE : BTN_DEFAULT);
        snprintf(t, sizeof(t), "HUD: %s  [F1]", g->hud_on ? "ON" : "OFF");
        styled_button(ui, AT(24, h - 424, 140, 28), t, ACT_MENU, 242, g->hud_on ? BTN_ACTIVE : BTN_DEFAULT);
        snprintf(t, sizeof(t), "Aim Guide: %s", g->steer_guide_on ? "ON" : "OFF");
        styled_button(ui, AT(170, h - 424, 140, 28), t, ACT_MENU, 243, g->steer_guide_on ? BTN_ACTIVE : BTN_DEFAULT);

        /* Right column: terrain CDLOD presets + camera & controls */
        snprintf(t, sizeof(t), "TERRAIN DETAIL (CDLOD %.2fx)", g->lod_scale);
        section(ui, ox + 330, oy + h - 72, 266, t);
        static const char *lodNames[7] = { "1. Low", "2. Normal", "3. High", "4. Ultra", "5. Extreme", "6. Insane", "7. Sub-Metre+" };
        static const float lodVals[7]  = { 0.45f, 1.00f, 1.75f, 2.80f, 4.20f, 6.00f, 8.50f };
        for (int i = 0; i < 7; i++) {
            bool cur = fabsf(g->lod_scale - lodVals[i]) < 0.12f;
            float colX = (i < 6) ? (330.0f + (float)(i % 2) * 136.0f) : 330.0f;
            float rowY = h - 106.0f - (float)(i / 2) * 32.0f;
            float bw = (i < 6) ? 130.0f : 266.0f;
            styled_button(ui, AT(colX, rowY, bw, 27), lodNames[i], ACT_MENU, 230 + i, cur ? BTN_ACTIVE : BTN_DEFAULT);
        }
        section(ui, ox + 330, oy + h - 242, 266, "CAMERA & DESKTOP CONTROLS");
        snprintf(t, sizeof(t), "Mouse / Touchpad Steering: %s  [,]", g->mouse_steer ? "ON" : "OFF");
        styled_button(ui, AT(330, h - 278, 266, 28), t, ACT_MENU, 240, g->mouse_steer ? BTN_ACTIVE : BTN_DEFAULT);
        snprintf(t, sizeof(t), "Ski Camera: %s  [C]  (Scroll = Zoom)", hm_game_cam_name(g->cam_mode));
        styled_button(ui, AT(330, h - 314, 266, 28), t, ACT_MENU, 241, BTN_DEFAULT);
        card(ui, AT(330, 74, 266, 108),
             " SKIING (1:1 Browser Controls):\n"
             "  Cursor / A,D = Carve \xC2\xB7 W/Up = Tuck \xC2\xB7 S = Tall\n"
             "  LClick/Shift = Brake (Attack if armed)\n"
             "  RClick/X = 180 Switch \xC2\xB7 Z/Space = Skate\n"
             " DUNGEON & CAMP (56\xC2\xB0 Isometric):\n"
             "  WASD = Screen Move \xC2\xB7 Shift = Walk \xC2\xB7 C = Dodge\n"
             "  LClick = Attack toward cursor \xC2\xB7 RClick = Walk",
             F(10.5f, WT_MEDIUM), C(0.84f, 0.92f, 0.99f, 0.95f), C(0.08f, 0.13f, 0.22f, 0.85f), 7.0f, ALIGN_LEFT);
    }

    /* Subtle divider above the bottom actions */
    fill_rect(ui, AT(24, 62, w - 48, 1), C(0.65f, 0.82f, 1.0f, 0.22f));
    /* Bottom destination & quit bar */
    styled_button(ui, AT(24, 18, 128, 34), "Threewaters", ACT_MENU, 11, BTN_DEFAULT);
    styled_button(ui, AT(160, 18, 128, 34), "Enter Deeps", ACT_MENU, 12, BTN_DEFAULT);
    styled_button(ui, AT(296, 18, 128, 34), "Village Raid!", ACT_MENU, 13, BTN_DEFAULT);
    styled_button(ui, AT(432, 18, 92, 34), "Resume", ACT_MENU, 1, BTN_PRIMARY);
    styled_button(ui, AT(532, 18, 64, 34), "Quit", ACT_MENU, 99, BTN_DANGER);
#undef AT
}

/* `rebuildPackItems` */
static void draw_pack(hm_ui *ui) {
    hm_game *g = ui->game;
    const float w = 520, h = 460;
    rectf p = R(floorf((ui->W - w) * 0.5f), floorf((ui->H - h) * 0.5f), w, h);
    panel_frame(ui, p, C(0.05f, 0.09f, 0.15f, 0.94f), C(0.45f, 0.85f, 1.0f, 0.35f), 1.2f);
    float ox = p.x, oy = p.y;
#define AT(x, y, ww, hh) R(ox + (x), oy + (y), (ww), (hh))
    char t[512];
    snprintf(t, sizeof(t), "ADVENTURER'S PACK & GEAR  (Gold %d \xC2\xB7 Shards %d/3)", g->score.gold, g->score.shards);
    label(ui, AT(20, h - 42, w - 40, 26), t, F(17.0f, WT_BOLD), C(0.65f, 0.94f, 1.0f, 1.0f), ALIGN_LEFT, false);
    snprintf(t, sizeof(t), "Speed x%.2f \xC2\xB7 Damage x%.2f \xC2\xB7 Jump x%.2f \xC2\xB7 Ward %.0f%% \xC2\xB7 Captives Freed: %d\nLast d20 Roll: %s",
             g->combat.speed_mult, g->combat.damage_mult, g->combat.jump_mult,
             g->combat.ward_shield * 100.0f, g->village.captives_freed,
             g->combat.last_roll[0] ? g->combat.last_roll : "Roll a d20 in combat or dungeon!");
    label(ui, AT(20, h - 78, w - 40, 34), t, FM(11.5f, WT_MEDIUM), W(0.92f, 1.0f), ALIGN_LEFT, false);

    static const char *slot_names[5] = { "Skis", "Boots", "Arms", "Cloak", "Ward" };
    if (g->combat.pack_count == 0) {
        label(ui, AT(20, h - 140, w - 40, 44),
              "Your pack is empty! Slay Orcs/Draugr, open Dungeon Chests, or visit Ylva in Threewaters to collect gear & Forgotten Slope maps.",
              F(13.0f, WT_REGULAR), W(0.78f, 1.0f), ALIGN_LEFT, true);
    } else {
        int shown = g->combat.pack_count > 10 ? 10 : g->combat.pack_count;
        for (int i = 0; i < shown; i++) {
            const hm_item *it = &g->combat.pack[i];
            bool eq = (it->slot >= 0 && it->slot < 5 && g->combat.equipped[it->slot] == i);
            snprintf(t, sizeof(t), "%s[%s] %s  (+%.0f%% Spd / +%.0f%% Dmg)",
                     eq ? "\xE2\x98\x85 " : "", slot_names[((it->slot % 5) + 5) % 5], it->name,
                     it->speed_bonus * 100.0f, it->dmg_bonus * 100.0f);
            styled_button(ui, AT(20, h - 118 - (float)i * 31, w - 40, 27), t, ACT_EQUIP, i, eq ? BTN_ACTIVE : BTN_DEFAULT);
        }
    }
    styled_button(ui, AT(w - 110, 16, 90, 30), "Close [I]", ACT_MENU, 1, BTN_PRIMARY);
#undef AT
}

/* The run's finish sheet, with direct return-to-summit spectacle launchers */
static void draw_finish(hm_ui *ui) {
    const float w = 480, h = 300;
    rectf p = R(floorf((ui->W - w) * 0.5f), floorf((ui->H - h) * 0.5f), w, h);
    panel_frame(ui, p, C(0.05f, 0.09f, 0.16f, 0.94f), C(1.0f, 0.86f, 0.38f, 0.55f), 1.5f);
    float ox = p.x, oy = p.y;
#define AT(x, y, ww, hh) R(ox + (x), oy + (y), (ww), (hh))
    label(ui, AT(22, 106, 436, 174), ui->finish_body, F(13.5f, WT_SEMIBOLD), W(0.96f, 1.0f), ALIGN_CENTER, false);
    styled_button(ui, AT(20, 58, 104, 30), "Ice Jump", ACT_MENU, 20, BTN_DEFAULT);
    styled_button(ui, AT(131, 58, 104, 30), "Rocket Sled", ACT_MENU, 23, BTN_DEFAULT);
    styled_button(ui, AT(242, 58, 104, 30), "Invert World", ACT_MENU, 22, BTN_DEFAULT);
    styled_button(ui, AT(353, 58, 107, 30), "Wild Ride!", ACT_MENU, 24, BTN_DEFAULT);
    styled_button(ui, AT(20, 18, 138, 32), "Run Again", ACT_MENU, 14, BTN_DEFAULT);
    styled_button(ui, AT(171, 18, 138, 32), "Next Piste", ACT_MENU, 15, BTN_DEFAULT);
    styled_button(ui, AT(322, 18, 138, 32), "Threewaters", ACT_MENU, 11, BTN_DEFAULT);
#undef AT
}

/* ---------------- Callouts, HP bar, peer tags, bounty, signs and kill ladder (`HMCalloutOverlayView`) ---------------- */

static bool project_world(const hm_mat4 *vp, hm_vec3 w, float vw, float vh, float *ox, float *oy) {
    float cx = vp->m[0]*w.x + vp->m[4]*w.y + vp->m[8]*w.z  + vp->m[12];
    float cy = vp->m[1]*w.x + vp->m[5]*w.y + vp->m[9]*w.z  + vp->m[13];
    float cz = vp->m[2]*w.x + vp->m[6]*w.y + vp->m[10]*w.z + vp->m[14];
    float cw = vp->m[3]*w.x + vp->m[7]*w.y + vp->m[11]*w.z + vp->m[15];
    if (cw <= 0.1f || cz < 0.0f) return false;
    float nx = cx / cw, ny = cy / cw;
    if (nx < -1.15f || nx > 1.15f || ny < -1.15f || ny > 1.15f) return false;
    *ox = (nx * 0.5f + 0.5f) * vw;
    *oy = (ny * 0.5f + 0.5f) * vh;
    return true;
}

static void draw_callouts(hm_ui *ui) {
    hm_game *g = ui->game;
    float vw = ui->W, vh = ui->H;
    char t[256];

    /* 1. Floating 3D-projected damage / crit / cleave / miss callouts (`slopeDice.ts`) */
    for (int i = 0; i < HM_MAX_CALLOUTS; i++) {
        const hm_callout *co = &g->combat.callouts[i];
        if (!co->active || co->life <= 0.0f) continue;
        float px, py;
        if (!project_world(&g->view_proj, hm_v3(co->x, co->y, co->z), vw, vh, &px, &py)) continue;
        float alpha = fminf(1.0f, co->life / fmaxf(co->max_life * 0.35f, 0.1f));
        rgba col = W(0.98f, alpha);
        float fsz = 14.0f;
        if (co->style == 1)      { col = C(1.0f, 0.86f, 0.25f, alpha); fsz = 17.5f; }
        else if (co->style == 2) { col = W(0.74f, alpha * 0.85f); fsz = 12.5f; }
        else if (co->style == 3) { col = C(1.0f, 0.32f, 0.24f, alpha); fsz = 18.5f; }
        font_spec fs = F(fsz, WT_HEAVY);
        float tw = text_width(ui, co->text, fs);
        draw_text(ui, px - tw * 0.5f + 1.0f, py - 1.0f, co->text, fs, W(0.0f, alpha * 0.82f));
        draw_text(ui, px - tw * 0.5f, py, co->text, fs, col);
    }

    /* 2. Floating target HP bar above the locked enemy */
    if (g->combat.enabled && !g->combat.free_aim && g->combat.locked_idx >= 0 && g->combat.locked_idx < HM_MAX_FOES) {
        const hm_foe *lf = &g->combat.foes[g->combat.locked_idx];
        if (lf->alive && !lf->dying) {
            float px, py;
            if (project_world(&g->view_proj, hm_v3(lf->x, lf->y + lf->scale * 2.45f, lf->z), vw, vh, &px, &py)) {
                float bw = 96.0f, bh = 8.0f;
                rectf bg = R(px - bw * 0.5f, py, bw, bh);
                fill_rrect(ui, bg, 3.0f, C(0.04f, 0.07f, 0.12f, 0.78f));
                float frac = hm_clampf(lf->hp / fmaxf(lf->max_hp, 1.0f), 0.0f, 1.0f);
                fill_rrect(ui, R(bg.x + 1, bg.y + 1, (bw - 2) * frac, bh - 2), 2.0f, C(0.96f, 0.26f, 0.20f, 0.95f));
                snprintf(t, sizeof(t), "%s  %.0f/%.0f", hm_foe_name(lf->kind), lf->hp, lf->max_hp);
                font_spec fs = F(11.0f, WT_BOLD);
                draw_text(ui, px - text_width(ui, t, fs) * 0.5f, py + 10.0f, t, fs, C(1.0f, 0.92f, 0.65f, 0.96f));
            }
        }
    }

    /* 3. Floating name tags above remote peer riders (`slopePeers.ts`) */
    for (int i = 0; i < HM_MAX_PEERS; i++) {
        const hm_peer_rider *pr = &g->peers.peers[i];
        if (!pr->active || pr->run_idx != g->active_run) continue;
        float px, py;
        if (!project_world(&g->view_proj, hm_v3(pr->x, pr->y + 2.35f, pr->z), vw, vh, &px, &py)) continue;
        const char *nm = pr->name[0] ? pr->name : "Peer";
        font_spec fs = F(12.0f, WT_BOLD);
        float tw = text_width(ui, nm, fs), th = line_height(ui, fs);
        fill_rrect(ui, R(px - tw * 0.5f - 6, py - 2, tw + 12, th + 4), 5.0f, C(0.04f, 0.07f, 0.12f, 0.72f));
        draw_text(ui, px - tw * 0.5f, py, nm, fs, C(pr->r, pr->g, pr->b, 0.98f));
    }

    /* 3b. Active Threewaters mountain bounty pill (top right, under the minimap) & nearby trail fork signs (`slopeSign.ts`) */
    if (g->village.bounty.active && g->dungeon.mode == HM_CAVE_NONE) {
        int cur = (g->village.bounty.kind == 1) ? g->score.tricks_landed : g->score.foes_slain;
        int done = cur - g->village.bounty.start_val;
        if (done < 0) done = 0;
        snprintf(t, sizeof(t), "BOUNTY: %s (%d/%d)  +%dg", g->village.bounty.title, done, g->village.bounty.goal, g->village.bounty.reward_gold);
        rectf br = R(vw - 280, vh - 252, 264, 26);
        fill_rrect(ui, br, 7.0f, C(0.06f, 0.10f, 0.16f, 0.78f));
        draw_text(ui, br.x + 10, br.y + 6, t, F(11.0f, WT_BOLD),
                  done >= g->village.bounty.goal ? C(0.35f, 0.96f, 0.55f, 1.0f) : C(1.0f, 0.86f, 0.36f, 1.0f));
    }
    if (g->dungeon.mode == HM_CAVE_NONE && g->active_run >= 0 && g->active_run < g->slice.run_count) {
        const hm_run *ar = &g->slice.runs[g->active_run];
        const float sfr[2] = { 0.03f, 0.42f };
        for (int si = 0; si < 2 && ar->count > 6; si++) {
            int idx = (int)((float)(ar->count - 2) * sfr[si]);
            if (idx < 1) idx = 1;
            float sx = ar->points[idx].x, sz_p = ar->points[idx].y;
            float dx = sx - g->skier.x, dz = sz_p - g->skier.z;
            if (dx * dx + dz * dz < 65.0f * 65.0f) {
                float sy = hm_slice_height(&g->slice, sx, sz_p);
                float px, py;
                if (project_world(&g->view_proj, hm_v3(sx, sy + 3.6f, sz_p), vw, vh, &px, &py)) {
                    const hm_run *nr = &g->slice.runs[(g->active_run + 1) % g->slice.run_count];
                    snprintf(t, sizeof(t), "<- %s  |  %s ->", hm_run_label(ar), hm_run_label(nr));
                    font_spec fs = F(11.0f, WT_BOLD);
                    float tw = text_width(ui, t, fs), th = line_height(ui, fs);
                    rectf tp = R(px - tw * 0.5f - 8, py - 3, tw + 16, th + 6);
                    fill_rrect(ui, tp, 4.0f, C(0.12f, 0.29f, 0.21f, 0.86f));
                    stroke_rrect(ui, inset(tp, 0.5f), 4.0f, 1.0f, C(0.96f, 0.94f, 0.90f, 0.85f));
                    draw_text(ui, px - tw * 0.5f, py, t, fs, C(0.96f, 0.95f, 0.90f, 0.96f));
                }
            }
        }
    }

    /* 4. Weapon kill-ladder progress bar, sword charge & aim mode pill (bottom left when armed) */
    if (g->combat.enabled && g->dungeon.mode == HM_CAVE_NONE) {
        int to_next = 0;
        (void)hm_combat_arm_for_slain(g->score.foes_slain, &to_next);
        rectf box = R(16, 18, 344, 54);
        fill_rrect(ui, box, 9.0f, C(0.04f, 0.08f, 0.14f, 0.74f));
        stroke_rrect(ui, inset(box, 0.5f), 9.0f, 1.0f, C(0.55f, 0.84f, 1.0f, 0.28f));
        snprintf(t, sizeof(t), "%s  [%s]  \xC2\xB7  HP %.0f/%.0f  \xC2\xB7  Slain %d",
                 hm_weapon_name(g->combat.weapon), g->combat.free_aim ? "FREE AIM" : "AUTO-LOCK",
                 g->combat.player_hp, g->combat.player_max_hp, g->score.foes_slain);
        draw_text(ui, 26, 50, t, F(11.5f, WT_BOLD), W(0.96f, 1.0f));
        /* 7-tier kill-ladder segments + sword charge indicator */
        float segW = 42.0f, gap = 4.0f;
        for (int k = 0; k < HM_WEAP_COUNT; k++) {
            rgba c = (k == (int)g->combat.weapon) ? C(1.0f, 0.82f, 0.24f, 0.98f)
                   : (k <= g->combat.highest_unlocked) ? C(0.30f, 0.84f, 0.98f, 0.85f) : W(0.30f, 0.55f);
            fill_rrect(ui, R(26 + (float)k * (segW + gap), 34, segW, 7), 3.0f, c);
        }
        if (g->combat.weapon == HM_WEAP_SWORD && g->combat.sword_charge > 0.05f) {
            fill_rrect(ui, R(26, 23, 320.0f * g->combat.sword_charge, 6), 3.0f, C(1.0f, 0.42f, 0.18f, 0.96f));
        } else {
            if (to_next > 0) snprintf(t, sizeof(t), "%d kills to next arm  \xC2\xB7  [Tab] Target  [F] Aim  [B] Cycle Arm", to_next);
            else snprintf(t, sizeof(t), "MAX TIER UNLOCKED  \xC2\xB7  [Tab] Target  [F] Aim  [B] Cycle Arm");
            draw_text(ui, 26, 21, t, F(10.0f, WT_MEDIUM), C(0.72f, 0.88f, 0.98f, 0.92f));
        }
    }
}

/* ---------------- Corner minimap (`HMMinimapView`) and the ink resort map (`HMResortMapView`) ---------------- */

static rectf minimap_frame(const hm_ui *ui) { return R(ui->W - 216, ui->H - 216, 200, 200); }

static void draw_minimap(hm_ui *ui) {
    hm_game *g = ui->game;
    if (g->slice.run_count <= 0) return;
    rectf b = minimap_frame(ui);
    fill_rrect(ui, b, 10.0f, C(0.04f, 0.07f, 0.13f, 0.76f));
    stroke_rrect(ui, inset(b, 1.0f), 9.0f, 1.0f, W(0.85f, 0.25f));

    float x0 = g->slice.near_grid.x0, z0 = g->slice.near_grid.z0;
    float w  = (float)g->slice.near_grid.nx * g->slice.near_grid.cell;
    float h  = (float)g->slice.near_grid.nz * g->slice.near_grid.cell;
    float pad = 12.0f, mw = b.w - pad * 2.0f, mh = b.h - pad * 2.0f;
    float scale = fminf(mw / fmaxf(w, 1.0f), mh / fmaxf(h, 1.0f));
    float ox = b.x + pad + (mw - w * scale) * 0.5f;
    float oy = b.y + pad + (mh - h * scale) * 0.5f;
#define TO_X(wx) (ox + ((wx) - x0) * scale)
#define TO_Y(wz) (oy + (h - ((wz) - z0)) * scale)

    for (int ri = 0; ri < g->slice.run_count; ri++) {
        const hm_run *r = &g->slice.runs[ri];
        float lw = (ri == g->active_run) ? 2.4f : 1.1f;
        rgba c = (ri == g->active_run) ? C(0.35f, 0.85f, 1.0f, 0.95f) : W(0.75f, 0.42f);
        for (int k = 4; k < r->count; k += 4) {
            line(ui, TO_X(r->points[k - 4].x), TO_Y(r->points[k - 4].y), TO_X(r->points[k].x), TO_Y(r->points[k].y), lw, c);
        }
    }
    if (g->world.lake.valid) {
        float lx = TO_X(g->world.lake.cx), ly = TO_Y(g->world.lake.cz);
        fill_oval(ui, R(lx - 4, ly - 3, 8, 6), C(0.45f, 0.78f, 0.98f, 0.9f));
    }
    if (g->world.square.valid || g->world.house_count > 0) {
        float vx = g->world.square.valid ? g->world.square.x : g->world.houses[0].x;
        float vz = g->world.square.valid ? g->world.square.z : g->world.houses[0].z;
        fill_rect(ui, R(TO_X(vx) - 3.5f, TO_Y(vz) - 3.5f, 7, 7), C(1.0f, 0.82f, 0.25f, 0.95f));
    }
    if (g->active_run < g->dungeon.mouth_count) {
        hm_vec3 mp = g->dungeon.mouth_pos[g->active_run];
        fill_oval(ui, R(TO_X(mp.x) - 3.5f, TO_Y(mp.z) - 3.5f, 7, 7), C(1.0f, 0.45f, 0.12f, 0.95f));
    }
    if (g->combat.enabled) {
        for (int i = 0; i < g->combat.gpu_foe_count; i++) {
            fill_rect(ui, R(TO_X(g->combat.gpu_foes[i].x) - 1.8f, TO_Y(g->combat.gpu_foes[i].z) - 1.8f, 3.6f, 3.6f), C(0.95f, 0.22f, 0.22f, 0.9f));
        }
    }
    float ppx = TO_X(g->skier.x), ppy = TO_Y(g->skier.z);
    fill_oval(ui, R(ppx - 4, ppy - 4, 8, 8), W(1.0f, 1.0f));
    line(ui, ppx, ppy, ppx + sinf(g->skier.heading) * 10.0f, ppy - cosf(g->skier.heading) * 10.0f, 2.0f, C(0.2f, 1.0f, 0.6f, 1.0f));
#undef TO_X
#undef TO_Y
}

typedef struct { float x0, z0, w, h, scale, ox, oy; } map_metrics;

static map_metrics map_metrics_of(const hm_ui *ui) {
    const hm_game *g = ui->game;
    map_metrics m;
    m.x0 = g->slice.near_grid.x0;
    m.z0 = g->slice.near_grid.z0;
    m.w  = (float)g->slice.near_grid.nx * g->slice.near_grid.cell;
    m.h  = (float)g->slice.near_grid.nz * g->slice.near_grid.cell;
    float pad = 74.0f;
    float mw = ui->W - pad * 2.0f;
    float mh = ui->H - pad * 2.0f - 30.0f;
    m.scale = fminf(mw / fmaxf(m.w, 1.0f), mh / fmaxf(m.h, 1.0f));
    m.ox = pad + (mw - m.w * m.scale) * 0.5f;
    m.oy = pad + (mh - m.h * m.scale) * 0.5f;
    return m;
}

static void map_click(hm_ui *ui, float cx, float cy) {
    hm_game *g = ui->game;
    map_metrics m = map_metrics_of(ui);
    /* A click near any piste drops in at its summit */
    int best_run = -1;
    float best_d = 38.0f;
    for (int ri = 0; ri < g->slice.run_count; ri++) {
        const hm_run *r = &g->slice.runs[ri];
        for (int k = 0; k < r->count; k += 3) {
            float px = m.ox + (r->points[k].x - m.x0) * m.scale;
            float py = m.oy + (m.h - (r->points[k].y - m.z0)) * m.scale;
            float d = hypotf(cx - px, cy - py);
            if (d < best_d) { best_d = d; best_run = ri; }
        }
    }
    if (best_run >= 0) {
        hm_game_reset_run(g, best_run);
        hide_all_overlays(ui);
    } else {
        hm_ui_toggle_map(ui);
    }
}

static void draw_map(hm_ui *ui) {
    hm_game *g = ui->game;
    rectf bounds = R(0, 0, ui->W, ui->H);
    /* Warm parchment & alpine ink cartography backdrop */
    fill_rrect(ui, inset(bounds, 24), 16.0f, C(0.93f, 0.90f, 0.83f, 0.96f));
    stroke_rrect(ui, inset(bounds, 28), 13.0f, 2.0f, C(0.22f, 0.20f, 0.18f, 0.75f));
    draw_text(ui, 54, ui->H - 64, "GRAND HORSE MOUNTAIN \xE2\x80\x94 PISTE & VALLEY CARTOGRAPHY",
              (font_spec){ 22.0f, WT_BOLD, FACE_SERIF }, C(0.14f, 0.16f, 0.20f, 1.0f));
    draw_text(ui, 54, ui->H - 84, "Click any piste line to drop in at its summit \xC2\xB7 Press [M] or click margin to close",
              F(12.5f, WT_MEDIUM), C(0.32f, 0.30f, 0.28f, 1.0f));

    map_metrics m = map_metrics_of(ui);
#define TO_X(wx) (m.ox + ((wx) - m.x0) * m.scale)
#define TO_Y(wz) (m.oy + (m.h - ((wz) - m.z0)) * m.scale)

    /* Contour bands drawn from the near grid's elevation, every sixth cell (or sparser, so the dots never
     * overlap: drawn blended here, they would darken where they did) */
    const hm_grid *ng = &g->slice.near_grid;
    int step = 6;
    while ((float)step * ng->cell * m.scale < 4.0f) step += 6;
    rgba contour = C(0.55f, 0.52f, 0.46f, 0.26f);
    for (int iz = 0; iz < ng->nz; iz += step) {
        for (int ix = 0; ix < ng->nx; ix += step) {
            float elev = ng->data[iz * ng->nx + ix];
            if (isnan(elev)) continue;
            if (((int)(elev / 40.0f) & 1) == 0) {
                fill_rect(ui, R(TO_X(ng->x0 + ix * ng->cell) - 2, TO_Y(ng->z0 + iz * ng->cell) - 2, 4, 4), contour);
            }
        }
    }

    /* Forgotten slope backcountry trail (dashed gold line) */
    if (g->world.trail_count > 1) {
        rgba gold = C(0.78f, 0.55f, 0.08f, 0.9f);
        float phase = 0.0f; /* along the dash pattern { 6 on, 5 off } */
        for (int i = 1; i < g->world.trail_count; i++) {
            float ax = TO_X(g->world.trail_pts[i - 1].x), ay = TO_Y(g->world.trail_pts[i - 1].z);
            float bx = TO_X(g->world.trail_pts[i].x), by = TO_Y(g->world.trail_pts[i].z);
            float len = hypotf(bx - ax, by - ay), at = 0.0f;
            while (at < len) {
                float inCycle = fmodf(phase, 11.0f);
                float span = (inCycle < 6.0f) ? (6.0f - inCycle) : (11.0f - inCycle);
                float e = fminf(at + span, len);
                if (inCycle < 6.0f) {
                    float t0 = at / len, t1 = e / len;
                    line(ui, ax + (bx - ax) * t0, ay + (by - ay) * t0, ax + (bx - ax) * t1, ay + (by - ay) * t1, 2.0f, gold);
                }
                phase += e - at;
                at = e;
            }
        }
    }

    /* Every piste colour-coded by alpine grading + summit labels & medals */
    static const rgba pisteCols[6] = {
        { 0.12f, 0.46f, 0.86f, 0.95f }, { 0.84f, 0.18f, 0.20f, 0.95f }, { 0.12f, 0.14f, 0.18f, 0.95f },
        { 0.14f, 0.58f, 0.32f, 0.95f }, { 0.78f, 0.22f, 0.18f, 0.95f }, { 0.42f, 0.18f, 0.68f, 0.95f }
    };
    font_spec lbl = F(11.5f, WT_BOLD);
    rgba lblCol = C(0.12f, 0.12f, 0.14f, 1.0f);
    char t[160];
    for (int ri = 0; ri < g->slice.run_count; ri++) {
        const hm_run *r = &g->slice.runs[ri];
        float lw = (ri == g->active_run) ? 4.4f : 2.6f;
        for (int k = 2; k < r->count; k += 2) {
            line(ui, TO_X(r->points[k - 2].x), TO_Y(r->points[k - 2].y), TO_X(r->points[k].x), TO_Y(r->points[k].y), lw, pisteCols[ri % 6]);
        }
        int bm = g->score.best_runs[ri].best_medal;
        const char *mTag = bm == 3 ? " [GOLD]" : (bm == 2 ? " [SILVER]" : (bm == 1 ? " [BRONZE]" : ""));
        snprintf(t, sizeof(t), "%d. %s%s", ri + 1, hm_run_label(r), mTag);
        draw_text(ui, TO_X(r->points[0].x) + 8, TO_Y(r->points[0].y) - 6, t, lbl, lblCol);
    }

    /* Threewaters village + frozen tarn + cave mouths */
    if (g->world.lake.valid) {
        float lx = TO_X(g->world.lake.cx), ly = TO_Y(g->world.lake.cz);
        fill_oval(ui, R(lx - 14, ly - 9, 28, 18), C(0.35f, 0.66f, 0.88f, 0.9f));
        draw_text(ui, lx + 16, ly - 6, "Threewaters Tarn", lbl, lblCol);
    }
    for (int i = 0; i < g->dungeon.mouth_count; i++) {
        float cx = TO_X(g->dungeon.mouth_pos[i].x), cy = TO_Y(g->dungeon.mouth_pos[i].z);
        fill_oval(ui, R(cx - 4.5f, cy - 4.5f, 9, 9), C(0.86f, 0.36f, 0.08f, 0.95f));
    }

    /* Live player marker */
    float px = TO_X(g->skier.x), py = TO_Y(g->skier.z);
    fill_oval(ui, R(px - 6, py - 6, 12, 12), C(0.95f, 0.15f, 0.15f, 1.0f));
    stroke_oval(ui, R(px - 6, py - 6, 12, 12), 2.0f, W(1.0f, 1.0f));
#undef TO_X
#undef TO_Y
}

/* ---------------- HUD, banner and prompt (refreshed as `drawInMTKView:` refreshes its labels) ---------------- */

static void update_hud_text(hm_ui *ui) {
    hm_game *g = ui->game;
    const hm_run *r = &g->slice.runs[g->active_run];
    int terrain_tris = g->cdlod.visible_count * HM_CDLOD_PATCH_RES * HM_CDLOD_PATCH_RES * 2;
    float drop_m = fmaxf(0.0f, g->skier.start_y - g->skier.y);
    float gold_t = 0.0f;
    hm_score_medal_times(r, &gold_t, NULL, NULL);
    const char *camName = hm_game_cam_name(g->cam_mode);
    const char *stance = g->skier.riding_switch ? " [SWITCH]" : "";
    const char *demoTag = g->demo_mode ? " [DEMO]" : "";

    char lockTag[64] = "";
    if (g->combat.enabled && g->combat.locked_idx >= 0 && g->combat.locked_idx < HM_MAX_FOES) {
        const hm_foe *lf = &g->combat.foes[g->combat.locked_idx];
        if (lf->alive) snprintf(lockTag, sizeof(lockTag), " -> %s %.0f/%.0f", hm_foe_name(lf->kind), lf->hp, lf->max_hp);
    }
    ui->hud_debug = g->show_debug_hud;
    if (!g->show_debug_hud) {
        snprintf(ui->hud, sizeof(ui->hud),
            "  %s (%d/%d)%s%s  \xC2\xB7  %.0f km/h  \xC2\xB7  Drop %.0fm  \xC2\xB7  %.1fs (Gold %.0fs)  \xC2\xB7  %s  \xC2\xB7  %s  \xC2\xB7  %s\n"
            "  Score %d (%.1fx)  \xC2\xB7  Gates %d/%d  \xC2\xB7  Gold %d  \xC2\xB7  Shards %d/3  \xC2\xB7  Orcs: %s%s  \xC2\xB7  [Esc] Menu  [I] Pack  [M] Map",
            hm_run_label(r), g->active_run + 1, g->slice.run_count, stance, demoTag,
            g->skier.speed * 3.6f, drop_m, g->score.run_time, gold_t,
            g->skier.on_foot ? "On Foot" : hm_game_rider_name(g->rider_kind),
            hm_game_weather_name(g->weather),
            hm_game_aa_name(g->aa_mode),
            g->score.score, g->score.flow, g->score.gates_hit, g->score.gates_total,
            g->score.gold, g->score.shards,
            g->combat.enabled ? hm_weapon_name(g->combat.weapon) : "OFF", lockTag);
    } else {
        snprintf(ui->hud, sizeof(ui->hud),
            "GRAND HORSE MOUNTAIN  (Native C11 + Direct3D 11 \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 Roll: %s)\n"
            "Run: %s (%d/%d)%s%s  Time: %.1fs (Gold %.0fs)  Drop: %.0fm  Speed: %.0f km/h  Gates: %d/%d  Tricks: %d  Gold: %d  Shards: %d/3  HP: %.0f\n"
            "Arms: %s (%s)  Pack: %d  LOD: %s (%.2fx)  Mat: %s  Bloom: %s  Mouse: %s  Perf: %.0f FPS (%.2f ms, %.2fM tris)\n"
            "Ski: [Mouse/WASD] Carve/Tuck  [LClick/Shift] Brake/Attack  [RClick/X] 180 Switch  [Z/Space] Skate  [Scroll] Zoom  [C] Cam (%s)\n"
            "Dungeon/Foot: [WASD] Screen-Move  [Shift] Walk  [C] Dodge Roll  [LClick] Attack  [RClick] Walk-to-Cursor  [Esc] Resort/Graphics Menu",
            hm_game_aa_name(g->aa_mode), hm_game_tonemap_name(g->tonemap_mode),
            hm_game_rider_name(g->rider_kind),
            hm_game_weather_name(g->weather),
            g->skier.on_foot ? "On Foot" : (g->dungeon.mode != HM_CAVE_NONE ? g->dungeon.seed_label : camName),
            g->combat.last_roll[0] ? g->combat.last_roll : "-",
            hm_run_label(r), g->active_run + 1, g->slice.run_count, stance, demoTag,
            g->score.run_time, gold_t, drop_m, g->skier.speed * 3.6f,
            g->score.gates_hit, g->score.gates_total, g->score.tricks_landed,
            g->score.gold, g->score.shards, g->combat.player_hp,
            hm_weapon_name(g->combat.weapon), g->combat.enabled ? "ON" : "OFF", g->combat.pack_count,
            hm_game_lod_name(g), g->lod_scale,
            g->ultra_materials ? "Ultra+" : "Standard", g->bloom_on ? "ON" : "OFF",
            g->mouse_steer ? "ON" : "OFF",
            g->fps_smooth, g->frame_ms, (float)terrain_tris / 1000000.0f, camName);
    }
}

/* ---------------- Frame ---------------- */

static void flush(hm_ui *ui, ID3D11RenderTargetView *rtv, float w, float h) {
    ID3D11DeviceContext *c = ui->ctx;
    if (ui->atlas_dirty) {
        ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)ui->atlas_tex, 0, NULL, ui->atlas, ATLAS_W, 0);
        ui->atlas_dirty = false;
    }
    if (ui->vcount == 0) return;
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource *)ui->vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    memcpy(m.pData, ui->verts, (size_t)ui->vcount * sizeof(ui_vert));
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)ui->vb, 0);
    float cbd[4] = { w, h, 1.0f / ATLAS_W, 1.0f / ATLAS_H };
    if (SUCCEEDED(ID3D11DeviceContext_Map(c, (ID3D11Resource *)ui->cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, cbd, sizeof(cbd));
        ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)ui->cb, 0);
    }
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, NULL);
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, w, h, 0.0f, 1.0f };
    ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
    ID3D11DeviceContext_RSSetState(c, ui->rs);
    float factor[4] = { 0, 0, 0, 0 };
    ID3D11DeviceContext_OMSetBlendState(c, ui->blend, factor, 0xffffffffu);
    ID3D11DeviceContext_OMSetDepthStencilState(c, ui->ds, 0);
    UINT stride = sizeof(ui_vert), offset = 0;
    ID3D11DeviceContext_IASetVertexBuffers(c, 0, 1, &ui->vb, &stride, &offset);
    ID3D11DeviceContext_IASetInputLayout(c, ui->il);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(c, ui->vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, ui->ps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(c, 0, 1, &ui->cb);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &ui->cb);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &ui->atlas_srv);
    ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &ui->smp);
    ID3D11DeviceContext_Draw(c, (UINT)ui->vcount, 0);
    ID3D11ShaderResourceView *none = NULL;
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &none);
}

void hm_ui_draw(hm_ui *ui, ID3D11RenderTargetView *rtv, float w, float h, float scale) {
    hm_game *g = ui->game;
    ui->scale = scale > 0.25f ? scale : 1.0f;
    ui->W = w / ui->scale;
    ui->H = h / ui->scale;
    ui->vcount = 0;
    ui->button_count = 0;

    /* The run's finish sheet comes up once when the finish line is crossed */
    if (g->score.run_finished && !ui->finish_sheet_shown) {
        ui->finish_sheet_shown = true;
        show_finish_summary(ui);
    } else if (!g->score.run_finished && ui->finish_sheet_shown) {
        ui->finish_sheet_shown = false;
    }
    if (++ui->hud_counter >= 4 || !ui->hud[0]) {
        ui->hud_counter = 0;
        update_hud_text(ui);
    }

    /* Bottom to top, as the macOS host adds its views */
    /* Browser-style desktop steering guide (`#aim` in `game/slope.ts` L7281-7407) when enabled in Settings */
    if (g->hud_on && g->steer_guide_on && g->mouse_steer && !g->demo_mode && !g->paused && !ui->menu_visible
        && !ui->pack_visible && !ui->map_visible && g->dungeon.mode == HM_CAVE_NONE && !g->skier.on_foot && !g->skier.fallen
        && g->cam_mode != HM_CAM_FREE && g->cam_mode != HM_CAM_ISO) {
        float reach   = hm_clampf(0.30f * fminf(ui->W, ui->H), 120.0f, 340.0f);
        float reach_x = fmaxf(reach, hm_clampf(0.42f * ui->W, 160.0f, 640.0f));
        float cx = ui->W * 0.5f, cy = ui->H * 0.5f;
        /* Subtle wide guide frame + skid threshold lines at +/- 0.8 (`SKID_FROM`), readable on snow & night sky */
        stroke_rrect(ui, R(cx - reach_x, cy - reach, reach_x * 2.0f, reach * 2.0f), 26.0f, 2.0f, C(0.08f, 0.14f, 0.24f, 0.18f));
        stroke_rrect(ui, R(cx - reach_x, cy - reach, reach_x * 2.0f, reach * 2.0f), 26.0f, 1.0f, W(1.0f, 0.26f));
        float skid_x = reach_x * 0.80f;
        line(ui, cx - skid_x, cy - reach * 0.35f, cx - skid_x, cy + reach * 0.35f, 1.25f, C(0.82f, 0.48f, 0.12f, 0.26f));
        line(ui, cx + skid_x, cy - reach * 0.35f, cx + skid_x, cy + reach * 0.35f, 1.25f, C(0.82f, 0.48f, 0.12f, 0.26f));
        /* Subtle Tuck / Straight hints */
        label(ui, R(cx - 40.0f, cy + reach + 4.0f, 80.0f, 16.0f), "Tuck",     F(10.5f, WT_MEDIUM), C(0.10f, 0.18f, 0.28f, 0.42f), ALIGN_CENTER, false);
        label(ui, R(cx - 40.0f, cy - reach - 18.0f, 80.0f, 16.0f), "Straight", F(10.5f, WT_MEDIUM), C(0.10f, 0.18f, 0.28f, 0.42f), ALIGN_CENTER, false);
        /* Live steering mark at `(ask_x * reach_x, ask_y * reach)` only when actively steering off-center */
        if (hypotf(g->skier.ask_x, g->skier.ask_y) > 0.04f) {
            float dx = cx + hm_clampf(g->skier.ask_x, -1.0f, 1.0f) * reach_x;
            float dy = cy + hm_clampf(g->skier.ask_y, -1.0f, 1.0f) * reach;
            bool skidding = fabsf(g->skier.ask_x) >= 0.80f;
            rgba dot_col = skidding ? C(1.0f, 0.72f, 0.24f, 0.92f) : C(0.28f, 0.80f, 0.96f, 0.88f);
            fill_oval(ui, R(dx - 5.5f, dy - 5.5f, 11.0f, 11.0f), dot_col);
            stroke_oval(ui, R(dx - 8.5f, dy - 8.5f, 17.0f, 17.0f), 1.5f, C(0.06f, 0.12f, 0.22f, 0.48f));
        }
    }
    draw_callouts(ui);

    /* Compact alpine HUD & quick-access toolbar (toggleable via Settings -> HUD or [F1]) */
    if (g->hud_on) {
        float maxHudW = fmaxf(520.0f, ui->W - 468.0f);
        float hudW = ui->hud_debug ? fminf(1120.0f, ui->W - 248.0f) : fminf(860.0f, maxHudW);
        rectf hudFrame = ui->hud_debug ? R(16, ui->H - 122, hudW, 106) : R(16, ui->H - 62, hudW, 46);
        card(ui, hudFrame, ui->hud, FM(12.0f, WT_MEDIUM), W(0.96f, 1.0f), C(0.04f, 0.07f, 0.12f, 0.68f), 8.0f, ALIGN_LEFT);
        float bx = ui->hud_debug ? 16.0f : (16.0f + hudW + 10.0f);
        float by = ui->hud_debug ? (ui->H - 156.0f) : (ui->H - 54.0f);
        styled_button(ui, R(bx,       by, 68, 28), "Menu", ACT_TOGGLE_MENU, 0, BTN_DEFAULT);
        styled_button(ui, R(bx + 74,  by, 68, 28), "Pack", ACT_TOGGLE_PACK, 0, BTN_DEFAULT);
        styled_button(ui, R(bx + 148, by, 68, 28), "Map",  ACT_TOGGLE_MAP,  0, BTN_DEFAULT);
    } else {
        /* Keep a single compact corner Menu button when HUD is hidden so mouse users can always reopen Settings */
        styled_button(ui, R(16, ui->H - 44, 64, 26), "Menu", ACT_TOGGLE_MENU, 0, BTN_DEFAULT);
    }

    /* Centred event / trick / medal banner */
    if (g->score.banner_timer > 0.0f) {
        char t[512];
        snprintf(t, sizeof(t), "%s\n%s", g->score.banner_title, g->score.banner_sub);
        card(ui, R(floorf((ui->W - 580) * 0.5f), ui->H - 196, 580, 56), t, F(15.0f, WT_BOLD),
             C(1.0f, 0.92f, 0.58f, 1.0f), C(0.06f, 0.11f, 0.20f, 0.80f), 10.0f, ALIGN_CENTER);
    }
    /* Bottom context interaction prompt */
    if (g->context_prompt[0]) {
        card(ui, R(floorf((ui->W - 700) * 0.5f), 22, 700, 34), g->context_prompt, F(13.5f, WT_SEMIBOLD),
             C(0.65f, 0.95f, 1.0f, 1.0f), C(0.05f, 0.09f, 0.16f, 0.84f), 8.0f, ALIGN_CENTER);
    }
    /* Top-right live corner minimap (click to open the ink resort map) */
    if (g->hud_on && g->minimap_on && g->dungeon.mode == HM_CAVE_NONE) draw_minimap(ui);

    if (ui->menu_visible) draw_menu(ui);
    if (ui->pack_visible) draw_pack(ui);
    if (ui->map_visible) draw_map(ui);
    if (ui->finish_visible) draw_finish(ui);

    flush(ui, rtv, w, h);
}

/* ---------------- Pointer ---------------- */

static const button *hit_button(const hm_ui *ui, float x, float y) {
    for (int i = ui->button_count - 1; i >= 0; i--) {
        if (point_in(ui->buttons[i].r, x, y)) return &ui->buttons[i];
    }
    return NULL;
}

static bool panel_hit(const hm_ui *ui, float x, float y) {
    if (ui->finish_visible && point_in(R(floorf((ui->W - 480) * 0.5f), floorf((ui->H - 300) * 0.5f), 480, 300), x, y)) return true;
    if (ui->pack_visible && point_in(R(floorf((ui->W - 520) * 0.5f), floorf((ui->H - 460) * 0.5f), 520, 460), x, y)) return true;
    if (ui->menu_visible && point_in(R(floorf((ui->W - 620) * 0.5f), floorf((ui->H - 510) * 0.5f), 620, 510), x, y)) return true;
    return false;
}

bool hm_ui_mouse_down(hm_ui *ui, float px, float py) {
    float x = px / ui->scale, y = ui->H - py / ui->scale;
    ui->mouse_x = x;
    ui->mouse_y = y;
    /* The finish sheet lies over the map, the map over everything else */
    const button *b = hit_button(ui, x, y);
    bool overFinish = ui->finish_visible && panel_hit(ui, x, y) &&
                      point_in(R(floorf((ui->W - 480) * 0.5f), floorf((ui->H - 300) * 0.5f), 480, 300), x, y);
    if (ui->map_visible && !overFinish) {
        map_click(ui, x, y);
        return true;
    }
    if (b) {
        ui->pressed = *b;
        ui->has_pressed = true;
        return true;
    }
    if (panel_hit(ui, x, y)) return true;
    hm_game *g = ui->game;
    if (g->hud_on && g->minimap_on && g->dungeon.mode == HM_CAVE_NONE && point_in(minimap_frame(ui), x, y)) {
        hm_ui_toggle_map(ui);
        return true;
    }
    return false;
}

void hm_ui_mouse_up(hm_ui *ui, float px, float py) {
    float x = px / ui->scale, y = ui->H - py / ui->scale;
    ui->mouse_x = x;
    ui->mouse_y = y;
    if (!ui->has_pressed) return;
    ui->has_pressed = false;
    const button *b = hit_button(ui, x, y);
    if (b && b->kind == ui->pressed.kind && b->tag == ui->pressed.tag) run_action(ui, b);
}

void hm_ui_mouse_move(hm_ui *ui, float px, float py) {
    ui->mouse_x = px / ui->scale;
    ui->mouse_y = ui->H - py / ui->scale;
}

/* ---------------- Making it ---------------- */

hm_ui *hm_ui_create(ID3D11Device *dev, ID3D11DeviceContext *ctx, const char *hlsl_dir, const char *cache_dir,
                    hm_game *game, char *err, int err_cap) {
    hm_ui *ui = (hm_ui *)calloc(1, sizeof(hm_ui));
    if (!ui) return NULL;
    ui->dev = dev;
    ui->ctx = ctx;
    ui->game = game;
    ui->scale = 1.0f;
    ui->verts = (ui_vert *)malloc(UI_MAX_VERTS * sizeof(ui_vert));
    ui->atlas = (uint8_t *)calloc((size_t)ATLAS_W * ATLAS_H, 1);
    if (!ui->verts || !ui->atlas) { snprintf(err, (size_t)err_cap, "out of memory"); hm_ui_destroy(ui); return NULL; }

    ID3DBlob *vsb = hm_render_compile(hlsl_dir, cache_dir, "hm_ui.hlsl", "ui_vertex", "vs_5_0", err, err_cap);
    ID3DBlob *psb = vsb ? hm_render_compile(hlsl_dir, cache_dir, "hm_ui.hlsl", "ui_fragment", "ps_5_0", err, err_cap) : NULL;
    if (!vsb || !psb) { SAFE_RELEASE(vsb); hm_ui_destroy(ui); return NULL; }
    ID3D11Device_CreateVertexShader(dev, ID3D10Blob_GetBufferPointer(vsb), ID3D10Blob_GetBufferSize(vsb), NULL, &ui->vs);
    ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(psb), ID3D10Blob_GetBufferSize(psb), NULL, &ui->ps);
    D3D11_INPUT_ELEMENT_DESC el[5] = {
        { "ATTR", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "ATTR", 1, DXGI_FORMAT_R32G32_FLOAT,       0, 8,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "ATTR", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "ATTR", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "ATTR", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    ID3D11Device_CreateInputLayout(dev, el, 5, ID3D10Blob_GetBufferPointer(vsb), ID3D10Blob_GetBufferSize(vsb), &ui->il);
    SAFE_RELEASE(vsb);
    SAFE_RELEASE(psb);

    D3D11_BUFFER_DESC bd = { 0 };
    bd.ByteWidth = UI_MAX_VERTS * sizeof(ui_vert);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(dev, &bd, NULL, &ui->vb);
    bd.ByteWidth = 16;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ID3D11Device_CreateBuffer(dev, &bd, NULL, &ui->cb);

    D3D11_BLEND_DESC bl;
    memset(&bl, 0, sizeof(bl));
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11Device_CreateBlendState(dev, &bl, &ui->blend);
    D3D11_RASTERIZER_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    ID3D11Device_CreateRasterizerState(dev, &rd, &ui->rs);
    D3D11_DEPTH_STENCIL_DESC dd;
    memset(&dd, 0, sizeof(dd));
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ID3D11Device_CreateDepthStencilState(dev, &dd, &ui->ds);
    D3D11_SAMPLER_DESC sd;
    memset(&sd, 0, sizeof(sd));
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11Device_CreateSamplerState(dev, &sd, &ui->smp);

    D3D11_TEXTURE2D_DESC td = { 0 };
    td.Width = ATLAS_W;
    td.Height = ATLAS_H;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Device_CreateTexture2D(dev, &td, NULL, &ui->atlas_tex);
    if (ui->atlas_tex) ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)ui->atlas_tex, NULL, &ui->atlas_srv);

    ui->hdc = CreateCompatibleDC(NULL);
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = 256;
    bi.bmiHeader.biHeight = -256;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    ui->dib = CreateDIBSection(ui->hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ui->dib_bits = (uint8_t *)bits;
    if (ui->dib) SelectObject(ui->hdc, ui->dib);
    reset_atlas(ui);

    if (!ui->vs || !ui->ps || !ui->il || !ui->vb || !ui->cb || !ui->blend || !ui->atlas_srv || !ui->dib) {
        snprintf(err, (size_t)err_cap, "creating the overlay's resources failed");
        hm_ui_destroy(ui);
        return NULL;
    }
    return ui;
}

void hm_ui_destroy(hm_ui *ui) {
    if (!ui) return;
    SAFE_RELEASE(ui->vs); SAFE_RELEASE(ui->ps); SAFE_RELEASE(ui->il);
    SAFE_RELEASE(ui->vb); SAFE_RELEASE(ui->cb);
    SAFE_RELEASE(ui->blend); SAFE_RELEASE(ui->rs); SAFE_RELEASE(ui->ds); SAFE_RELEASE(ui->smp);
    SAFE_RELEASE(ui->atlas_srv); SAFE_RELEASE(ui->atlas_tex);
    for (int i = 0; i < ui->font_count; i++) {
        if (ui->fonts[i].hf) DeleteObject(ui->fonts[i].hf);
        if (ui->fonts[i].fallback) DeleteObject(ui->fonts[i].fallback);
        free(ui->fonts[i].extra);
    }
    if (ui->hdc) DeleteDC(ui->hdc);
    if (ui->dib) DeleteObject(ui->dib);
    free(ui->verts);
    free(ui->atlas);
    free(ui);
}
