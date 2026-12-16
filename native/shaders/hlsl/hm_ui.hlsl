/*
 * Grand Horse Mountain — Windows overlay (HUD, menus, maps), drawn over the finished frame.
 *
 * The macOS host draws these with AppKit; the Windows host draws them itself (`platform/windows/hm_win_ui.c`) as
 * quads, each shaded by its kind: a flat colour, a glyph from the text atlas, or the signed distance to a rounded
 * box, a line or an ellipse, which gives smooth edges without multisampling.
 */

cbuffer UiCB : register(b0) {
    float2 screenSize;   /* pixels */
    float2 atlasInvSize; /* 1 / atlas pixels */
};

Texture2D<float> atlas : register(t0);
SamplerState sAtlas : register(s0);

struct UiVertex {
    float2 pos    : ATTR0; /* pixels, origin top-left */
    float2 local  : ATTR1; /* box/line/ellipse: pixels from its centre (line: from its start); text: atlas pixels */
    float4 color  : ATTR2;
    float4 shape  : ATTR3; /* x = kind, y/z = half size (line: length, half width), w = corner radius */
    float4 stroke : ATTR4; /* x = stroke width (0 = filled) */
};

struct UiOut {
    float4 position : SV_Position;
    float2 local    : TEXCOORD0;
    float4 color    : TEXCOORD1;
    nointerpolation float4 shape  : TEXCOORD2;
    nointerpolation float4 stroke : TEXCOORD3;
};

UiOut ui_vertex(UiVertex v) {
    UiOut o;
    o.position = float4(v.pos.x / screenSize.x * 2.0f - 1.0f, 1.0f - v.pos.y / screenSize.y * 2.0f, 0.0f, 1.0f);
    o.local = v.local;
    o.color = v.color;
    o.shape = v.shape;
    o.stroke = v.stroke;
    return o;
}

static float boxDistance(float2 p, float2 halfSize, float radius) {
    float2 q = abs(p) - halfSize + radius;
    return length(max(q, 0.0f)) + min(max(q.x, q.y), 0.0f) - radius;
}

float4 ui_fragment(UiOut i) : SV_Target {
    int kind = (int)(i.shape.x + 0.5f);
    float a = 1.0f;
    if (kind == 1) {
        a = atlas.SampleLevel(sAtlas, i.local * atlasInvSize, 0);
    } else if (kind == 2 || kind == 4) {
        float d;
        if (kind == 2) {
            d = boxDistance(i.local, i.shape.yz, i.shape.w);
        } else {
            float2 r = max(i.shape.yz, 0.5f);
            d = (length(i.local / r) - 1.0f) * min(r.x, r.y);
        }
        /* A stroke is centred on the edge, as AppKit strokes a path */
        if (i.stroke.x > 0.0f) d = abs(d) - i.stroke.x * 0.5f;
        a = saturate(0.5f - d);
    } else if (kind == 3) {
        /* A line from (0,0) to (length,0) in its own frame, butt-capped as AppKit's default */
        float d = max(abs(i.local.y) - i.shape.z, max(-i.local.x, i.local.x - i.shape.y));
        a = saturate(0.5f - d);
    }
    return float4(i.color.rgb, i.color.a * a);
}
